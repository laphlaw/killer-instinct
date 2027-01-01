#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>
#import <GameController/GameController.h>
#import <QuartzCore/QuartzCore.h>
#include <assert.h>
#include "runtime/fmv_viewer.h"
#include "platform/desktop/shared/menu.h"
#include "platform/desktop/shared/tick_budget.h"
#include "platform/desktop/shared/runtime.h"

@class GameView;

static GCController *pads[2];
static unsigned padMenuHeld[2], padSuppressed[2], padCaptureHeld[2];
static bool padReset[2], padCoin[2];
static const unsigned keyboardMap[2][10] = {
    {0, 2, 13, 1, 3, 5, 4, 9, 11, 45},
    {123, 124, 126, 125, 32, 34, 31, 38, 40, 37},
};

static unsigned controllerFightButtons(GCExtendedGamepad *pad, unsigned p);

void ki_desktop_clear_menu_input(void) {
    ki_desktop_clear_input();
    ki_desktop.startRequested = ki_desktop.backRequested = false;
    for (unsigned p = 0; p < 2; ++p) {
        GCExtendedGamepad *pad = pads[p].extendedGamepad;
        padSuppressed[p] = pad ? controllerFightButtons(pad, p) : 0;
        padReset[p] = pad.buttonMenu.pressed;
        padCoin[p] = pad.buttonOptions.pressed;
    }
}

#include "input.inc"

void ki_desktop_host_default_keys(unsigned keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS]) {
    memcpy(keys, keyboardMap, sizeof keyboardMap);
}

/* Names for keys that type nothing, as SDL names them. */
static const char *specialKeyName(unsigned key) {
    static const struct {
        uint8_t key;
        const char *name;
    } names[] = {
        {48, "Tab"},        {49, "Space"},    {51, "Backspace"}, {53, "Escape"},   {71, "Clear"},
        {76, "Enter"},      {96, "F5"},       {97, "F6"},        {98, "F7"},       {99, "F3"},
        {100, "F8"},        {101, "F9"},      {103, "F11"},      {105, "F13"},     {107, "F14"},
        {109, "F10"},       {111, "F12"},     {113, "F15"},      {114, "Help"},    {115, "Home"},
        {116, "Page Up"},   {117, "Delete"},  {118, "F4"},       {119, "End"},     {120, "F2"},
        {121, "Page Down"}, {122, "F1"},      {123, "Left"},     {124, "Right"},   {125, "Down"},
        {126, "Up"},        {65, "Keypad ."}, {67, "Keypad *"},  {69, "Keypad +"}, {75, "Keypad /"},
        {78, "Keypad -"},   {81, "Keypad ="}, {82, "Keypad 0"},  {83, "Keypad 1"}, {84, "Keypad 2"},
        {85, "Keypad 3"},   {86, "Keypad 4"}, {87, "Keypad 5"},  {88, "Keypad 6"}, {89, "Keypad 7"},
        {91, "Keypad 8"},   {92, "Keypad 9"},
    };

    for (unsigned i = 0; i < sizeof names / sizeof *names; ++i) {
        if (names[i].key == key) {
            return names[i].name;
        }
    }
    return NULL;
}

/* A key's label on the current keyboard layout, such as "F" or ";". */
const char *ki_desktop_host_key_name(unsigned key) {
    static char names[KI_DESKTOP_KEY_COUNT][16];
    if (key >= KI_DESKTOP_KEY_COUNT) {
        return "None";
    }
    const char *special = specialKeyName(key);
    if (special) {
        return special;
    }
    snprintf(names[key], sizeof names[key], "Key %u", key);
    TISInputSourceRef source = TISCopyCurrentKeyboardLayoutInputSource();
    CFDataRef layout =
        source ? TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData) : NULL;
    UniChar chars[4];
    UniCharCount length = 0;
    UInt32 dead = 0;
    if (layout &&
        UCKeyTranslate((const UCKeyboardLayout *)CFDataGetBytePtr(layout), (UInt16)key,
                       kUCKeyActionDisplay, 0, LMGetKbdType(), kUCKeyTranslateNoDeadKeysBit, &dead,
                       4, &length, chars) == noErr &&
        length && chars[0] > ' ') {
        NSString *label = [NSString stringWithCharacters:chars length:length].uppercaseString;
        snprintf(names[key], sizeof names[key], "%s", label.UTF8String);
    }
    if (source) {
        CFRelease(source);
    }
    return names[key];
}

static KiPadStyle padStyle(GCController *controller) {
    GCExtendedGamepad *pad = controller.extendedGamepad;
    if ([pad isKindOfClass:GCDualSenseGamepad.class] ||
        [pad isKindOfClass:GCDualShockGamepad.class]) {
        return KI_PAD_STYLE_PLAYSTATION;
    }
    NSString *category = controller.productCategory ?: @"";
    if ([category containsString:@"Switch"] || [category containsString:@"Nintendo"] ||
        [category containsString:@"Joy-Con"]) {
        return KI_PAD_STYLE_NINTENDO;
    }
    return KI_PAD_STYLE_XBOX;
}

static GCControllerButtonInput *padButton(GCExtendedGamepad *pad, unsigned input) {
    switch (input) {
    case KI_PAD_A:
        return pad.buttonA;
    case KI_PAD_B:
        return pad.buttonB;
    case KI_PAD_X:
        return pad.buttonX;
    case KI_PAD_Y:
        return pad.buttonY;
    case KI_PAD_RB:
        return pad.rightShoulder;
    case KI_PAD_LT:
        return pad.leftTrigger;
    case KI_PAD_RT:
        return pad.rightTrigger;
    default:
        return nil;
    }
}

/* The connected pad's own label for a face button, bumper or trigger, read
 * from its SF Symbol, such as "xmark.circle" for Cross or "r2.button..." for
 * R2. Sticks, the D-pad and unknown symbols use the style's table. */
const char *ki_desktop_host_pad_name(unsigned player, unsigned input) {
    static char names[2][KI_PAD_INPUTS][12];
    if (player >= 2 || input >= KI_PAD_INPUTS) {
        return ki_pad_input_name(KI_PAD_STYLE_XBOX, input);
    }
    GCController *controller = pads[player];
    const char *fallback = ki_pad_input_name(padStyle(controller), input);
    NSString *symbol = padButton(controller.extendedGamepad, input).sfSymbolsName;
    NSString *token = [symbol componentsSeparatedByString:@"."].firstObject;
    static NSDictionary<NSString *, NSString *> *shapes;
    if (!shapes) {
        shapes = @{
            @"xmark" : @"Cross",
            @"circle" : @"Circle",
            @"square" : @"Square",
            @"triangle" : @"Triangle"
        };
    }
    NSString *label = shapes[token];
    if (!label && token.length >= 1 && token.length <= 3 &&
        [token rangeOfCharacterFromSet:NSCharacterSet.alphanumericCharacterSet.invertedSet]
                .location == NSNotFound) {
        label = token.uppercaseString;
    }
    if (!label) {
        return fallback;
    }
    snprintf(names[player][input], sizeof names[player][input], "%s", label.UTF8String);
    return names[player][input];
}

@interface AppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property(strong) NSWindow *window;
@property(strong) GameView *view;
@property(strong) NSTimer *timer;
@property double previousTime;
@property double accumulator;
@property BOOL interrupted;
@end

/* Mac virtual key codes this view handles directly. */
enum {
    KEY_Z = 6,
    KEY_1 = 18,
    KEY_2 = 19,
    KEY_RETURN = 36,
    KEY_L = 37,
    KEY_PERIOD = 47,
    KEY_TAB = 48,
    KEY_SPACE = 49,
    KEY_GRAVE = 50,
    KEY_ESCAPE = 53,
    KEY_KEYPAD_ENTER = 76,
    KEY_F5 = 96,
    KEY_F12 = 111,
    KEY_LEFT = 123,
    KEY_RIGHT = 124,
    KEY_DOWN = 125,
    KEY_UP = 126,
    KEY_CODES = 128
};

/* Keys the window keeps for menus, pausing, stepping and cabinet coins. */
static bool reservedKey(unsigned k) {
    switch (k) {
    case KEY_1:
    case KEY_2:
    case KEY_RETURN:
    case KEY_PERIOD:
    case KEY_TAB:
    case KEY_SPACE:
    case KEY_GRAVE:
    case KEY_KEYPAD_ENTER:
    case KEY_F5:
    case KEY_F12:
        return true;
    default:
        return k >= KEY_CODES;
    }
}

static bool shiftHeld(NSEvent *event) {
    return !!(event.modifierFlags & NSEventModifierFlagShift);
}

/* Arrows move, Return selects and Escape goes back. During a movie, Space
 * and L also reach it, and held keys repeat. */
static void menuKeyDown(NSEvent *event) {
    unsigned k = event.keyCode;
    KiMenuCommand command = KI_MENU_UP;
    const bool repeatingTransport = ki_desktop_fmv_playing() || ki_desktop_combo_watching();
    bool handle = !(repeatingTransport && event.isARepeat);
    switch (k) {
    case KEY_UP:
        command = KI_MENU_UP;
        break;
    case KEY_DOWN:
        command = KI_MENU_DOWN;
        break;
    case KEY_LEFT:
        command = KI_MENU_LEFT;
        break;
    case KEY_RIGHT:
        command = KI_MENU_RIGHT;
        break;
    case KEY_SPACE:
        handle = handle && ki_desktop_fmv_playing();
        command = KI_MENU_SELECT;
        break;
    case KEY_L:
        handle = handle && ki_desktop_fmv_playing();
        command = KI_MENU_LOOP;
        break;
    case KEY_Z:
        handle = !event.isARepeat;
        command = KI_MENU_DETAILS;
        break;
    case KEY_RETURN:
    case KEY_KEYPAD_ENTER:
        handle = !event.isARepeat;
        command = KI_MENU_SELECT;
        break;
    case KEY_ESCAPE:
        handle = !event.isARepeat;
        command = KI_MENU_BACK;
        break;
    default:
        handle = false;
        break;
    }
    if (handle) {
        if (repeatingTransport && (k == KEY_LEFT || k == KEY_RIGHT)) {
            ki_desktop.keys[k] = true;
        }
        ki_desktop_menu_command(command);
    }
}

/* Returns true when the title menu took the key. Coin switches still reach
 * the cabinet. */
static bool titleKeyDown(NSEvent *event) {
    switch (event.keyCode) {
    case KEY_UP:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_UP, 0));
        return true;
    case KEY_DOWN:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_DOWN, 0));
        return true;
    case KEY_LEFT:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_LEFT, 0));
        return true;
    case KEY_RIGHT:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_RIGHT, 0));
        return true;
    case KEY_RETURN:
    case KEY_KEYPAD_ENTER:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_SELECT, shiftHeld(event)));
        return true;
    case KEY_ESCAPE:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_BACK, 0));
        return true;
    case KEY_1:
    case KEY_2:
        return false;
    default:
        return true;
    }
}

static void pickerKeyDown(unsigned k) {
    if (k == KEY_RETURN || k == KEY_KEYPAD_ENTER) {
        ki_desktop.startRequested = true;
    } else if (k == KEY_ESCAPE) {
        ki_desktop.backRequested = true;
    } else if (k < KEY_CODES) {
        ki_desktop.keys[k] = true;
        sampleInput();
    }
}

static bool cpuStopped(void) {
    return (ki_desktop_is_arcade() || ki_desktop_cabinet_demo()) &&
           ki_desktop_current_cpu()->stopped;
}

/* Return starts, restarts or resets; Escape goes back. */
static void startKeyDown(NSEvent *event) {
    if (event.keyCode == KEY_RETURN) {
        if (cpuStopped()) {
            ki_desktop_restart_arcade();
            ki_desktop_render();
        } else if (ki_desktop.options.sessionEnabled) {
            ki_desktop_request_session_start(shiftHeld(event));
        } else {
            ki_desktop.options.demo = false;
            ki_desktop_reset_from_input();
            ki_desktop_render();
        }
    } else if (cpuStopped()) {
        ki_desktop_return_to_arcade(KI_SESSION_SELECT);
        ki_desktop_render();
    } else {
        ki_desktop.backRequested = true;
        ki_desktop.paused = false;
    }
}

static void gameKeyDown(NSEvent *event) {
    unsigned k = event.keyCode;
    if (ki_desktop.session.cabinet && (k == KEY_1 || k == KEY_2)) {
        ki_session_cabinet_input(&ki_desktop.session, k == KEY_1 ? 1 : 2, 0);
        ki_desktop.paused = false;
    } else if (ki_desktop.session.cabinet && k == KEY_RETURN && cpuStopped()) {
        ki_desktop_restart_arcade();
        ki_desktop_render();
    } else if ((ki_desktop.session.cabinet ||
                ki_desktop.session.phase == KI_SESSION_VERSUS_CONTINUE) &&
               k == KEY_RETURN) {
        ki_desktop_request_session_start(shiftHeld(event));
        ki_desktop.paused = false;
    } else if (ki_desktop.options.sessionEnabled && ki_session_attract(&ki_desktop.session) &&
               !ki_desktop.session.cabinet) {
        /* The waking key is consumed; key-up cannot recolor/confirm selection. */
        ki_desktop.backRequested = true;
        ki_desktop.paused = false;
    } else if (k == KEY_RETURN || (k == KEY_ESCAPE && ki_desktop.options.sessionEnabled)) {
        startKeyDown(event);
    } else if (k == KEY_SPACE && (!ki_desktop.options.sessionEnabled || ki_desktop_is_arcade() ||
                                  ki_desktop.session.phase == KI_SESSION_FIGHT)) {
        ki_desktop.paused = !ki_desktop.paused;
    } else if (k == KEY_PERIOD && ki_desktop.paused) {
        sampleInput();
        ki_desktop_tick();
        ki_desktop_render();
    } else if (k == KEY_GRAVE) {
        ki_desktop.boxes = !ki_desktop.boxes;
        ki_desktop_render();
    } else if (k == KEY_F5 && !ki_desktop.options.sessionEnabled && !ki_desktop_cpu_driven() &&
               !ki_desktop.practice.active) {
        ki_desktop_reset();
        ki_desktop.options.demo = true;
        ki_desktop.paused = false;
    } else if (k < KEY_CODES) {
        ki_desktop.keys[k] = true;
        sampleInput();
    }
}

@interface GameView : NSView
@property NSRect gameRect;
@property(strong) CALayer *overlay;
@end
@implementation GameView

- (BOOL)acceptsFirstResponder {
    return YES;
}

- (BOOL)isFlipped {
    return YES;
}

- (BOOL)wantsUpdateLayer {
    return YES;
}

- (void)updateLayer {
    CGFloat scale = MIN(self.bounds.size.width / ki_desktop.imageWidth,
                        self.bounds.size.height / ki_desktop.imageHeight);
    self.gameRect = NSMakeRect((self.bounds.size.width - ki_desktop.imageWidth * scale) / 2,
                               (self.bounds.size.height - ki_desktop.imageHeight * scale) / 2,
                               ki_desktop.imageWidth * scale, ki_desktop.imageHeight * scale);

    CGImageRef image = ki_desktop_copy_image(ki_desktop_display_pixels(), ki_desktop.imageWidth,
                                             ki_desktop.imageHeight);
    CALayer *layer = self.layer;
    CALayerContentsFilter filter =
        ki_desktop.bilinearFiltering ? kCAFilterLinear : kCAFilterNearest;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    layer.backgroundColor = NSColor.blackColor.CGColor;
    layer.contentsGravity = kCAGravityResizeAspect;
    layer.magnificationFilter = filter;
    layer.minificationFilter = filter;
    layer.contents = (__bridge id)image;
    [self updateOverlay:layer];
    [CATransaction commit];
    CGImageRelease(image);
}

/* Menus draw at the screen's resolution on a layer over the game image, so
 * their text stays sharp and the game keeps its own scaling. */
- (void)updateOverlay:(CALayer *)layer {
    static uint8_t *pixels;
    static size_t capacity;
    if (!self.overlay) {
        self.overlay = [CALayer layer];
        self.overlay.magnificationFilter = kCAFilterLinear;
        self.overlay.minificationFilter = kCAFilterLinear;
        [layer addSublayer:self.overlay];
    }
    CGFloat backing = self.window.backingScaleFactor > 0 ? self.window.backingScaleFactor : 1;
    unsigned width = (unsigned)MIN(lround(self.gameRect.size.width * backing), 8192L);
    unsigned height = (unsigned)MIN(lround(self.gameRect.size.height * backing), 8192L);
    size_t bytes = (size_t)width * height * 4;
    if (bytes > capacity) {
        uint8_t *grown = realloc(pixels, bytes);
        if (!grown) {
            self.overlay.hidden = YES;
            return;
        }
        pixels = grown;
        capacity = bytes;
    }
    if (!width || !height || !ki_desktop_menu_overlay(pixels, width, height)) {
        self.overlay.hidden = YES;
        self.overlay.contents = nil;
        return;
    }
    CGColorSpaceRef color = CGColorSpaceCreateDeviceRGB();
    CGContextRef context =
        CGBitmapContextCreate(pixels, width, height, 8, width * 4, color,
                              kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGImageRef image = CGBitmapContextCreateImage(context);
    CGContextRelease(context);
    CGColorSpaceRelease(color);
    self.overlay.frame = self.gameRect;
    self.overlay.contentsScale = backing;
    self.overlay.contents = (__bridge id)image;
    self.overlay.hidden = NO;
    CGImageRelease(image);
}

- (BOOL)performKeyEquivalent:(NSEvent *)event {
    NSEventModifierFlags modifiers =
        event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl |
                               NSEventModifierFlagOption | NSEventModifierFlagShift);
    if (modifiers == NSEventModifierFlagCommand &&
        [event.charactersIgnoringModifiers isEqual:@","]) {
        if (!event.isARepeat) {
            ki_desktop_menu_options();
        }
        [self setNeedsDisplay:YES];
        return YES;
    }
    if (modifiers == (NSEventModifierFlagCommand | NSEventModifierFlagControl) &&
        [event.charactersIgnoringModifiers isEqual:@"f"]) {
        if (!event.isARepeat) {
            ki_desktop_host_toggle_fullscreen();
        }
        return YES;
    }
    return [super performKeyEquivalent:event];
}

- (void)mouseDown:(NSEvent *)event {
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    if (NSPointInRect(point, self.gameRect)) {
        double x =
            (point.x - self.gameRect.origin.x) * ki_desktop.imageWidth / self.gameRect.size.width;
        double y =
            (point.y - self.gameRect.origin.y) * ki_desktop.imageHeight / self.gameRect.size.height;
        ki_desktop_menu_click(x, y);
        [self setNeedsDisplay:YES];
    }
}

- (void)scrollWheel:(NSEvent *)event {
    if (!ki_desktop_menu_active() || event.scrollingDeltaY == 0) {
        return;
    }
    if (ki_desktop_fmv_playing()) {
        return;
    }
    ki_desktop_menu_command(event.scrollingDeltaY > 0 ? KI_MENU_UP : KI_MENU_DOWN);
    [self setNeedsDisplay:YES];
}

- (void)keyDown:(NSEvent *)event {
    [self setNeedsDisplay:YES];
    unsigned k = event.keyCode;
    if (ki_desktop_menu_capturing()) {
        if (k == KEY_ESCAPE && !event.isARepeat) {
            ki_desktop_menu_capture_cancel();
        } else if (!event.isARepeat && !reservedKey(k)) {
            ki_desktop_menu_capture_key(k);
        }
        return;
    }
    if (!ki_desktop_combo_watching() && ki_desktop_combo_replay() &&
        (k == KEY_ESCAPE || k == KEY_RETURN || k == KEY_KEYPAD_ENTER)) {
        if (!event.isARepeat) {
            if (k == KEY_ESCAPE) {
                ki_desktop_menu_toggle(0);
            } else {
                ki_desktop_reset_from_input();
            }
        }
        return;
    }
    if (k == KEY_F12) {
        if (!event.isARepeat) {
            ki_desktop_menu_debug();
        }
        return;
    }
    if (k == KEY_TAB) {
        if (!event.isARepeat) {
            ki_desktop_menu_toggle(shiftHeld(event));
        }
        [self setNeedsDisplay:YES];
        return;
    }
    if (ki_desktop_menu_active()) {
        menuKeyDown(event);
        [self setNeedsDisplay:YES];
        return;
    }
    if (event.isARepeat || (ki_desktop_title_active() && titleKeyDown(event))) {
        return;
    }
    if (ki_desktop.localPicker) {
        pickerKeyDown(k);
        return;
    }
    if (ki_desktop.options.sessionEnabled && ki_desktop.session.phase == KI_SESSION_CREDITS) {
        ki_desktop.backRequested = true;
        ki_desktop.paused = false;
        return;
    }
    if (k == KEY_RETURN && ki_desktop_menu_can_pause(shiftHeld(event))) {
        ki_desktop_menu_toggle(shiftHeld(event));
        return;
    }
    gameKeyDown(event);
    [self setNeedsDisplay:YES];
}

- (void)keyUp:(NSEvent *)event {
    if (event.keyCode < 128) {
        ki_desktop.keys[event.keyCode] = false;
    }
    if (!ki_desktop_menu_active()) {
        sampleInput();
    }
}

@end

const char *ki_desktop_host_label(void) {
    return "MAC";
}

void ki_desktop_host_toggle_fullscreen(void) {
    [((AppDelegate *)NSApp.delegate).window toggleFullScreen:nil];
}

bool ki_desktop_host_has_logs(void) {
    return ki_diagnostics_directory() || ki_desktop.options.aiTracePath;
}

void ki_desktop_host_open_logs(void) {
    if (ki_desktop.options.aiTrace) {
        fflush(ki_desktop.options.aiTrace);
    }
    NSURL *url =
        [NSURL fileURLWithPath:ki_diagnostics_directory() ?: ki_desktop.options.aiTracePath];
    [[NSWorkspace sharedWorkspace] openURL:url];
}

@implementation AppDelegate

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    (void)note;
    fprintf(stderr, "MAC_INPUT initial_controllers=%lu keyboard_players=2 discovery=asynchronous\n",
            (unsigned long)GCController.controllers.count);
    NSMenu *menu = [NSMenu new];
    NSMenuItem *item = [NSMenuItem new];
    [menu addItem:item];
    NSMenu *app = [NSMenu new];
    item.submenu = app;
    [app addItemWithTitle:@"Quit Killer Instinct" action:@selector(terminate:) keyEquivalent:@"q"];
    NSApp.mainMenu = menu;
    self.window = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, 960, 720)
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                            NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    self.window.title = @"Killer Instinct";
    self.window.titleVisibility = NSWindowTitleHidden;
    self.window.contentMinSize = NSMakeSize(320, 240);
    self.window.delegate = self;
    self.window.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
    self.view = [[GameView alloc] initWithFrame:NSMakeRect(0, 0, 960, 720)];
    self.view.wantsLayer = YES;
    self.window.contentView = self.view;
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
    [self.window makeFirstResponder:self.view];
    [NSApp activateIgnoringOtherApps:YES];
    /* Players start full screen; window tests keep the plain window. */
    if (!ki_desktop.options.windowTest) {
        [self.window toggleFullScreen:nil];
    }
    self.previousTime = NSProcessInfo.processInfo.systemUptime;
    self.timer = [NSTimer timerWithTimeInterval:1.0 / 120
                                         target:self
                                       selector:@selector(pump:)
                                       userInfo:nil
                                        repeats:YES];
    [[NSRunLoop mainRunLoop] addTimer:self.timer forMode:NSRunLoopCommonModes];
    fprintf(stderr, "STAGE_MENU stages=%u\n", ki_stage_count());
    if (!ki_desktop.options.windowTest || ki_desktop.options.presentationUi) {
        ki_desktop_render();
    }
    if (ki_desktop.options.presentationUi) {
        ki_desktop_menu_preview();
    }
}

- (void)pollMenuControllers {
    connectControllers();
    for (unsigned p = 0; p < 2; ++p) {
        GCExtendedGamepad *pad = pads[p].extendedGamepad;
        unsigned buttons = pad ? controllerFightButtons(pad, p) : 0;
        padSuppressed[p] &= buttons;
        unsigned commands =
            (pad ? controllerDirections(pad) : 0) | (pad.buttonA.pressed ? 16 : 0) |
            (pad.buttonB.pressed ? 32 : 0) | (pad.buttonOptions.pressed ? 128 : 0) |
            (pad.leftTrigger.pressed ? 256 : 0) | (pad.leftThumbstickButton.pressed ? 512 : 0) |
            (pad.rightThumbstickButton.pressed ? 1024 : 0) | (pad.buttonHome.pressed ? 2048 : 0) |
            (pad.leftShoulder.pressed ? 64 : 0) | (pad.rightShoulder.pressed ? 4096 : 0);
        unsigned pressed = commands & ~padMenuHeld[p];
        padMenuHeld[p] = commands;
        /* Commands 4 and 8 are up and down. */
        pressed |= ki_desktop_menu_repeat(p, commands >> 2 & 3, pressed >> 2 & 3) << 2;
        bool start = pad.buttonMenu.pressed;
        ki_desktop.controllerStart[p] = start;
        bool startPressed = start && !padReset[p];
        padReset[p] = start;
        /* Configure Controls takes the next new press; Start cancels. */
        unsigned inputs = pad ? padInputs(pad) : 0, newInputs = inputs & ~padCaptureHeld[p];
        padCaptureHeld[p] = inputs;
        if (ki_desktop_menu_capturing()) {
            if (startPressed) {
                ki_desktop_menu_capture_cancel();
            } else if (newInputs) {
                ki_desktop_menu_capture_pad((unsigned)__builtin_ctz(newInputs));
            }
            [self.view setNeedsDisplay:YES];
            continue;
        }
        if (ki_desktop.options.sessionEnabled && ki_desktop.session.phase == KI_SESSION_CREDITS &&
            !ki_desktop_menu_active()) {
            if (pressed || startPressed) {
                ki_desktop.backRequested = true;
                ki_desktop.paused = false;
            }
            continue;
        }
        if (!ki_desktop_menu_active() && ki_desktop_title_active()) {
            if (startPressed || (pressed & 16)) {
                ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_SELECT, p));
            } else if (pressed & 4) {
                ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_UP, p));
            } else if (pressed & 8) {
                ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_DOWN, p));
            } else if (pressed & 1) {
                ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_LEFT, p));
            } else if (pressed & 2) {
                ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_RIGHT, p));
            } else if (pressed & 32) {
                ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_BACK, p));
            }
            if (ki_desktop_menu_active()) {
                return;
            }
            continue;
        }
        /* Trying a combo, as on the N64: Start goes back to the combo list and
         * Back (Create, View) restarts the attempt. */
        if (ki_desktop_combo_replay() && !ki_desktop_combo_watching() && p == 0 && startPressed) {
            ki_desktop_menu_toggle(p);
            return;
        }
        if (ki_desktop_combo_replay() && !ki_desktop_combo_watching() && p == 0 &&
            (pressed & 128)) {
            ki_desktop_reset_from_input();
            return;
        }
        if (startPressed && ki_desktop_menu_can_pause(p)) {
            ki_desktop_menu_toggle(p);
            return;
        }
        if (ki_desktop.localPicker && !ki_desktop_menu_active() && p == 0 && (pressed & 128)) {
            ki_desktop.backRequested = true;
        } else if (ki_desktop_menu_active() && (pressed & 256)) {
            ki_desktop_menu_command(KI_MENU_DETAILS);
            [self.view setNeedsDisplay:YES];
        } else if (ki_desktop_menu_active() && (pressed & (64 | 4096))) {
            /* L1 and R1 turn the move list's pages. */
            ki_desktop_menu_command((pressed & 64) ? KI_MENU_PREVIOUS_PAGE : KI_MENU_NEXT_PAGE);
            [self.view setNeedsDisplay:YES];
        } else if (ki_desktop_menu_active() && (pressed & 63)) {
            static const KiMenuCommand mapping[] = {KI_MENU_LEFT, KI_MENU_RIGHT,  KI_MENU_UP,
                                                    KI_MENU_DOWN, KI_MENU_SELECT, KI_MENU_BACK};
            for (unsigned i = 0; i < sizeof(mapping) / sizeof(mapping[0]); ++i) {
                if (!(pressed & (1u << i))) {
                    continue;
                }
                ki_desktop_menu_command(mapping[i]);
                [self.view setNeedsDisplay:YES];
                break;
            }
        } else if (!ki_desktop_menu_active() && startPressed) {
            if (ki_desktop.localPicker) {
                if (p == 0) {
                    ki_desktop.startRequested = true;
                }
            } else if ((ki_desktop_is_arcade() || ki_desktop_cabinet_demo()) &&
                       ki_desktop_current_cpu()->stopped) {
                ki_desktop_restart_arcade();
            } else if (ki_desktop.options.sessionEnabled) {
                ki_desktop_request_session_start(p);
                if (ki_desktop.session.cabinet ||
                    ki_desktop.session.phase == KI_SESSION_VERSUS_CONTINUE) {
                    ki_desktop.paused = false;
                }
            } else {
                ki_desktop_reset_from_input();
            }
        }
    }
}

/* Window test fixtures: a scripted focus loss and scheduled stage jumps. */
- (void)runWindowTestFixtures {
    /* Deterministic test-only notification fixture: exercise this delegate's
     * real focus callback without depending on desktop activation timing. */
    static BOOL focusTestDispatched = NO;
    if (ki_desktop.options.windowTest && ki_desktop.options.replay && !focusTestDispatched) {
        const char *probe = getenv("KI_WINDOW_TEST_RESIGN_TICK");
        if (probe && ki_desktop.game.simulation.tick >= strtoul(probe, NULL, 10)) {
            focusTestDispatched = YES;
            [self applicationDidResignActive:
                      [NSNotification notificationWithName:NSApplicationDidResignActiveNotification
                                                    object:NSApp]];
        }
    }
    if (ki_desktop.options.windowTest) {
        static unsigned jumpIndex;
        const char *schedule = getenv("KI_WINDOW_STAGE_JUMPS");
        if (schedule) {
            char *copy = strdup(schedule), *save = NULL;
            unsigned index = 0;
            for (char *part = strtok_r(copy, ",", &save); part;
                 part = strtok_r(NULL, ",", &save), ++index) {
                unsigned at;
                char key[80];
                if (index != jumpIndex || sscanf(part, "%u:%79s", &at, key) != 2) {
                    continue;
                }
                unsigned clock = ki_desktop.options.sessionEnabled ? ki_desktop.session.ticks
                                                                   : ki_desktop.totalTicks;
                if (clock >= at) {
                    int target = !strcmp(key, "automatic") ? -1 : ki_stage_index(key);
                    assert(target >= 0 || !strcmp(key, "automatic"));
                    assert(ki_desktop_stage_available(target));
                    fprintf(stderr, "STAGE_MENU_VALIDATION enabled=1 phase=%s cpu_mask=%u\n",
                            ki_session_phase_name(ki_desktop.session.phase),
                            ki_desktop.game.combat.cpu_mask);
                    ki_desktop_jump_stage(target);
                    self.accumulator = 0;
                    ++jumpIndex;
                    break;
                }
            }
            free(copy);
        }
    }
}

/* Runs the ticks that delta makes due, then draws once if any ran. */
- (void)runTicksWithMenuOpen:(BOOL)menuOpen {
    bool changed = false;
    while (self.accumulator >= 1.0 / KI_ARCADE_HZ) {
        if (ki_desktop.localPicker) {
            ki_desktop_step_local_picker();
            changed = true;
            if (!ki_desktop.localPicker) {
                self.accumulator = 0;
                break;
            }
            self.accumulator -= 1.0 / KI_ARCADE_HZ;
            continue;
        }
        ki_desktop_tick();
        self.accumulator -= 1.0 / KI_ARCADE_HZ;
        if ((ki_desktop_cpu_driven() || ki_desktop_cabinet_demo()) &&
            ki_desktop_current_cpu()->stopped) {
            self.accumulator = 0;
        }
        if (menuOpen && ki_desktop.paused) {
            self.accumulator = 0;
        }
        changed = true;
        if (ki_desktop.options.limit &&
            (ki_desktop.options.sessionEnabled
                 ? ki_desktop.session.ticks
                 : ki_desktop.game.simulation.tick) >= ki_desktop.options.limit) {
            ki_desktop_render();
            [self.view display];
            [NSApp terminate:nil];
            return;
        }
    }
    if (changed) {
        ki_desktop_render();
        [self.view setNeedsDisplay:YES];
    }
}

- (void)pump:(NSTimer *)timer {
    (void)timer;
    double priorTime = self.previousTime;
    double now = NSProcessInfo.processInfo.systemUptime, delta = now - priorTime;
    self.previousTime = now;
    ki_desktop_checkpoint_poll();
    BOOL menuWasOpen = ki_desktop_menu_active();
    if (!ki_desktop.options.windowTest && !ki_desktop.options.replay && NSApp.active) {
        [self pollMenuControllers];
    }
    BOOL menuOpen = ki_desktop_menu_active();
    if (menuOpen != menuWasOpen) {
        self.accumulator = 0;
        [self.view setNeedsDisplay:YES];
        return;
    }
    /* A debugger stop/OS suspension is a pause; ordinary render stalls preserve
     * all ticks. Explicit replay controls are consumed once per simulation tick. */
    if (delta > .25) {
        self.accumulator = 0;
        delta = 0;
    }
    if (menuOpen) {
        BOOL wasPlayingFmv = ki_desktop_fmv_playing() || ki_desktop_combo_watching();
        const unsigned held = ((padMenuHeld[0] | padMenuHeld[1]) & KI_FMV_HOLD_HORIZONTAL) |
                              (ki_desktop.keys[123] ? KI_FMV_HOLD_LEFT : 0) |
                              (ki_desktop.keys[124] ? KI_FMV_HOLD_RIGHT : 0);
        delta = ki_desktop_menu_slow_delta(delta, NSApp.active, held);
        if (wasPlayingFmv) {
            [self.view setNeedsDisplay:YES];
        }
        if (delta <= 0) {
            self.accumulator = 0;
            return;
        }
    }
    [self runWindowTestFixtures];
    bool active = NSApp.active || ki_desktop.options.windowTest;
    bool paused = ki_desktop.paused && !ki_desktop.localPicker;
    self.accumulator = ki_desktop_tick_budget(self.accumulator, delta, active, paused,
                                               self.interrupted);
    self.interrupted = !active || paused;
    if (!active) {
        ki_audio_pause(true);
        ki_desktop_clear_input();
        return;
    }
    bool sampledStop = !ki_desktop.localPicker &&
                       (ki_desktop_is_arcade() || ki_desktop_cabinet_demo()) &&
                       ki_desktop_current_cpu()->stopped;
    if (paused) {
        if (!menuOpen) {
            ki_audio_pause(true);
        }
        return;
    }
    if (!menuOpen) {
        ki_audio_pause(false);
    }
    if (!menuOpen && (ki_desktop.localPicker ||
                      (!ki_desktop.options.replay && !ki_desktop.options.demo && !sampledStop))) {
        sampleInput();
    }
    [self runTicksWithMenuOpen:menuOpen];
}

- (void)applicationDidResignActive:(NSNotification *)note {
    (void)note;
    /* Window tests already keep ticking while inactive. Keep their replay
     * edge history too; clearing it manufactures presses on the next tick. */
    if (ki_desktop.options.windowTest) {
        fprintf(stderr, "MAC_WINDOW_TEST_FOCUS tick=%u held=%u,%u previous=%u,%u\n",
                ki_desktop.game.simulation.tick, ki_desktop.held[0], ki_desktop.held[1],
                ki_desktop.previous[0], ki_desktop.previous[1]);
        return;
    }
    ki_audio_pause(true);
    ki_desktop_clear_input();
    self.interrupted = YES;
    self.accumulator = 0;
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app {
    (void)app;
    return YES;
}

- (void)applicationWillTerminate:(NSNotification *)note {
    (void)note;
    ki_desktop_finish();
}

@end

int ki_desktop_run_window(void) {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    AppDelegate *delegate = [AppDelegate new];
    NSApp.delegate = delegate;
    [NSApp run];
    return 0;
}
