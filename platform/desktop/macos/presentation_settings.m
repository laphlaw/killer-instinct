#import "presentation_settings.h"
#import <CommonCrypto/CommonDigest.h>
#include <math.h>
#include "platform/desktop/game/combo_presentation.h"

static NSDictionary *originalSelections(void) {
    return @{
        @"music" : @"original",
        @"sfx" : @"original",
        @"voices" : @"original",
        @"graphics" : @"original",
        @"fmvs" : @"original",
        @"viewport" : @"original-4:3",
        @"stages" : @"ki1",
        @"gameplay" : @"original"
    };
}

static void settingsError(NSError **error, NSString *message) {
    if (error) {
        *error = [NSError errorWithDomain:@"KIPresentation"
                                     code:1
                                 userInfo:@{NSLocalizedDescriptionKey : message}];
    }
}

@interface KiPresentationSettings ()
@property(readwrite, copy) NSString *preset;
@property(readwrite, copy) NSDictionary<NSString *, NSString *> *selections;
@property(copy) NSDictionary<NSString *, NSDictionary *> *presets;
@property(readwrite, copy) NSDictionary<NSString *, NSDictionary *> *musicPacks;
@property(readwrite, copy) NSDictionary<NSString *, NSDictionary *> *voicePacks;
@property(readwrite, copy) NSDictionary<NSString *, NSDictionary *> *graphicsPacks;
@end

/* Every cue in the plan routes to the original or, where supported, a replacement. */
static BOOL audioCuesValid(NSDictionary *plan, NSString *category) {
    for (NSString *cue in plan[category]) {
        NSDictionary *route = plan[category][cue];
        if (![route isKindOfClass:NSDictionary.class]) {
            return NO;
        }
        BOOL voiceCue = NO;
        for (unsigned i = 0; i < KI_COMBO_NONE; ++i) {
            if ([cue isEqual:@(ki_combo_cue((KiComboRating)i))]) {
                voiceCue = YES;
            }
        }
        BOOL supported =
            [category isEqual:@"voices"]
                ? voiceCue
                : [cue isEqual:@"music.selection"] || [cue isEqual:@"music.credits"] ||
                      [cue isEqual:@"music.humiliation"] ||
                      [cue rangeOfString:@"^music\\.stage\\.[a-z0-9]+(-[a-z0-9]+)*\\.slot[0-3]$"
                                 options:NSRegularExpressionSearch]
                              .location != NSNotFound;
        if (![route[@"provider"] isEqual:@"original"] &&
            !(supported && [route[@"provider"] isEqual:@"replacement"])) {
            return NO;
        }
    }
    return YES;
}

/* Checks one replacement route and its file. Returns the route with its path
 * and pack name; nil with *invalid set for a bad route, or nil for a read error. */
static NSDictionary *resolvedAudioRoute(NSDictionary *route, NSString *root, NSString *pack,
                                        NSString *category, NSString *name, NSError **error,
                                        BOOL *invalid) {
    NSString *relative = route[@"file"];
    if (![route[@"provider"] isEqual:@"replacement"] || ![route[@"pack"] isEqual:pack] ||
        ![relative isKindOfClass:NSString.class] || !relative.length || relative.isAbsolutePath ||
        [relative.pathComponents containsObject:@".."] || [relative containsString:@"\\"] ||
        ![route[@"channels"] isEqual:@1] || ![route[@"sample_rate"] isEqual:@31250] ||
        ![route[@"gain_db"] isKindOfClass:NSNumber.class] ||
        !isfinite([route[@"gain_db"] doubleValue]) || [route[@"gain_db"] doubleValue] < -60 ||
        [route[@"gain_db"] doubleValue] > 12) {
        *invalid = YES;
        return nil;
    }
    NSString *path =
        [[root stringByAppendingPathComponent:relative] stringByResolvingSymlinksInPath];
    if (![path hasPrefix:[root stringByAppendingString:@"/"]]) {
        *invalid = YES;
        return nil;
    }
    NSData *audio = [NSData dataWithContentsOfFile:path options:0 error:error];
    if (!audio) {
        return nil;
    }
    if (audio.length > 64 * 1024 * 1024) {
        *invalid = YES;
        return nil;
    }
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(audio.bytes, (CC_LONG)audio.length, digest);
    NSMutableString *hex = [NSMutableString new];
    for (unsigned i = 0; i < sizeof(digest); ++i) {
        [hex appendFormat:@"%02x", digest[i]];
    }
    if (![hex isEqual:route[@"sha256"]]) {
        *invalid = YES;
        return nil;
    }
    id loop = route[@"loop"];
    if ([category isEqual:@"voices"] && loop && loop != NSNull.null) {
        *invalid = YES;
        return nil;
    }
    if (loop && loop != NSNull.null &&
        (![loop isKindOfClass:NSDictionary.class] ||
         ![loop[@"start_frame"] isKindOfClass:NSNumber.class] ||
         ![loop[@"end_frame"] isKindOfClass:NSNumber.class] ||
         [loop[@"start_frame"] longLongValue] < 0 ||
         [loop[@"start_frame"] unsignedLongLongValue] >=
             [loop[@"end_frame"] unsignedLongLongValue] ||
         [loop[@"end_frame"] unsignedLongLongValue] > [route[@"frames"] unsignedLongLongValue])) {
        *invalid = YES;
        return nil;
    }
    NSMutableDictionary *result = [route mutableCopy];
    result[@"path"] = path;
    result[@"name"] = name;
    return result;
}

@implementation KiPresentationSettings

- (NSDictionary *)loadAudio:(NSString *)pack
                   category:(NSString *)category
                     preset:(NSString *)preset
                  directory:(NSString *)directory
                 selections:(NSDictionary *)selections
                      error:(NSError **)error {
    NSString *packKey = [category stringByAppendingString:@"_pack"];
    NSString *root =
        [[directory stringByDeletingLastPathComponent] stringByResolvingSymlinksInPath];
    NSData *bytes = [NSData
        dataWithContentsOfFile:[root stringByAppendingPathComponent:
                                         [NSString stringWithFormat:@"plans/%@.json", preset]]
                       options:0
                         error:error];
    if (!bytes) {
        return nil;
    }
    NSDictionary *plan = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:error];
    if (![plan isKindOfClass:NSDictionary.class] || ![plan[@"schema_version"] isEqual:@1] ||
        ![plan[@"preset"] isEqual:preset] || ![plan[@"selections"] isEqual:selections] ||
        ![plan[packKey] isKindOfClass:NSDictionary.class] || ![plan[packKey][@"id"] isEqual:pack] ||
        ![plan[category] isKindOfClass:NSDictionary.class]) {
        goto invalid;
    }
    if (!audioCuesValid(plan, category)) {
        goto invalid;
    }
    {
        NSMutableDictionary *tracks = [NSMutableDictionary new];
        for (NSString *cue in plan[category]) {
            NSDictionary *group = plan[category][cue];
            if ([group[@"provider"] isEqual:@"original"]) {
                continue;
            }
            id variants = group[@"variants"];
            if (variants &&
                (![category isEqual:@"voices"] || ![variants isKindOfClass:NSArray.class] ||
                 ![variants count] || [variants count] > 32)) {
                goto invalid;
            }
            NSMutableArray *resolved = [NSMutableArray new];
            for (NSDictionary *route in variants ?: @[ group ]) {
                if (![route isKindOfClass:NSDictionary.class]) {
                    goto invalid;
                }
                BOOL invalidRoute = NO;
                NSDictionary *result =
                    resolvedAudioRoute(route, root, pack, category, plan[packKey][@"name"] ?: pack,
                                       error, &invalidRoute);
                if (invalidRoute) {
                    goto invalid;
                }
                if (!result) {
                    return nil;
                }
                [resolved addObject:result];
            }
            tracks[cue] = variants
                              ? @{@"variants" : resolved, @"name" : plan[packKey][@"name"] ?: pack}
                              : resolved.firstObject;
        }
        return tracks;
    }
invalid:
    settingsError(error, @"Invalid or changed audio plan/media. Rebuild the audio pack.");
    return nil;
}

- (NSDictionary *)loadGraphics:(NSString *)pack
                        preset:(NSString *)preset
                     directory:(NSString *)directory
                    selections:(NSDictionary *)selections
                         error:(NSError **)error {
    NSString *root =
        [[directory stringByDeletingLastPathComponent] stringByResolvingSymlinksInPath];
    NSData *bytes = [NSData
        dataWithContentsOfFile:[root stringByAppendingPathComponent:
                                         [NSString stringWithFormat:@"plans/%@.json", preset]]
                       options:0
                         error:error];
    if (!bytes) {
        return nil;
    }
    NSDictionary *plan = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:error];
    if (![plan isKindOfClass:NSDictionary.class] || ![plan[@"selections"] isEqual:selections] ||
        ![plan[@"preset"] isEqual:preset] || ![plan[@"schema_version"] isEqual:@1] ||
        ![plan[@"graphics_pack"] isKindOfClass:NSDictionary.class] ||
        ![plan[@"graphics_pack"][@"id"] isEqual:pack] ||
        ![plan[@"graphics"] isKindOfClass:NSDictionary.class] ||
        ![[NSSet setWithArray:[plan[@"graphics"] allKeys]]
            isEqual:[NSSet setWithArray:@[ @"combo.crazy", @"combo.godlike" ]]]) {
        goto invalid;
    }
    {
        NSMutableDictionary *labels = [NSMutableDictionary new];
        for (NSString *cue in plan[@"graphics"]) {
            NSDictionary *route = plan[@"graphics"][cue];
            if (![route isKindOfClass:NSDictionary.class]) {
                goto invalid;
            }
            NSString *relative = route[@"file"];
            if (![route[@"pack"] isEqual:pack] || ![relative isKindOfClass:NSString.class] ||
                !relative.length || relative.isAbsolutePath ||
                [relative.pathComponents containsObject:@".."] || [relative containsString:@"\\"]) {
                goto invalid;
            }
            NSString *path =
                [[root stringByAppendingPathComponent:relative] stringByResolvingSymlinksInPath];
            if (![path hasPrefix:[root stringByAppendingString:@"/"]]) {
                goto invalid;
            }
            NSData *data = [NSData dataWithContentsOfFile:path options:0 error:error];
            if (!data) {
                return nil;
            }
            if (data.length < 8 || data.length > 8 + 150 * 32 * 3) {
                goto invalid;
            }
            const uint8_t *p = data.bytes;
            unsigned width = p[4] * 256 + p[5], height = p[6] * 256 + p[7];
            if (memcmp(p, "KICL", 4) || !width || width > 150 || !height || height > 32 ||
                data.length != 8 + width * height * 3 || ![route[@"width"] isEqual:@(width)] ||
                ![route[@"height"] isEqual:@(height)]) {
                goto invalid;
            }
            for (unsigned i = 8; i < data.length; i += 3) {
                if ((p[i] & 128) || p[i + 2] > 4) {
                    goto invalid;
                }
            }
            unsigned char digest[CC_SHA256_DIGEST_LENGTH];
            CC_SHA256(data.bytes, (CC_LONG)data.length, digest);
            NSMutableString *hex = [NSMutableString new];
            for (unsigned i = 0; i < sizeof(digest); ++i) {
                [hex appendFormat:@"%02x", digest[i]];
            }
            if (![hex isEqual:route[@"sha256"]]) {
                goto invalid;
            }
            NSMutableDictionary *label = [route mutableCopy];
            label[@"path"] = path;
            label[@"name"] = plan[@"graphics_pack"][@"name"] ?: pack;
            labels[cue] = label;
        }
        return labels;
    }
invalid:
    settingsError(error, @"Invalid or changed combo-label graphics pack.");
    return nil;
}

- (instancetype)initWithDirectory:(NSString *)directory error:(NSError **)error {
    if (!(self = [super init])) {
        return nil;
    }
    NSMutableDictionary *presets = [NSMutableDictionary new];
    NSMutableDictionary *packs = [NSMutableDictionary new];
    NSMutableDictionary *voices = [NSMutableDictionary new];
    NSMutableDictionary *graphics = [NSMutableDictionary new];
    for (NSString *identifier in @[ @"original", @"remastered" ]) {
        NSString *path = [directory
            stringByAppendingPathComponent:[identifier stringByAppendingPathExtension:@"json"]];
        NSData *bytes = [NSData dataWithContentsOfFile:path options:0 error:error];
        if (!bytes) {
            return nil;
        }
        id value = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:error];
        if (!value) {
            return nil;
        }
        NSDictionary *data = [value isKindOfClass:NSDictionary.class] ? value : nil;
        NSSet *keys = [NSSet setWithArray:@[ @"schema_version", @"id", @"selections" ]];
        id version = data[@"schema_version"];
        if (!data || ![[NSSet setWithArray:data.allKeys] isEqual:keys] ||
            ![version isKindOfClass:NSNumber.class] ||
            CFGetTypeID((__bridge CFTypeRef)version) == CFBooleanGetTypeID() ||
            ![version isEqual:@1] || ![data[@"id"] isEqual:identifier] ||
            ![data[@"selections"] isKindOfClass:NSDictionary.class] ||
            [data[@"selections"] count] != 8) {
            settingsError(
                error,
                [NSString stringWithFormat:@"%@ is not a supported presentation preset.", path]);
            return nil;
        }
        NSDictionary *selections = data[@"selections"];
        for (NSString *category in originalSelections()) {
            if (([category isEqual:@"music"] || [category isEqual:@"voices"] ||
                 [category isEqual:@"graphics"]) &&
                ![identifier isEqual:@"original"]) {
                continue;
            }
            if ([category isEqual:@"viewport"] && ![identifier isEqual:@"original"] &&
                [selections[category] isEqual:@"flat-16:9-poc"]) {
                continue;
            }
            if ([category isEqual:@"stages"] && ![identifier isEqual:@"original"] &&
                ([selections[category] isEqual:@"ki2"] ||
                 [selections[category] isEqual:@"random"])) {
                continue;
            }
            if ([category isEqual:@"gameplay"] && ![identifier isEqual:@"original"] &&
                [selections[category] isEqual:@"enhanced"]) {
                continue;
            }
            if (![selections[category] isEqual:originalSelections()[category]]) {
                settingsError(error, @"Unsupported presentation replacement.");
                return nil;
            }
        }
        if (![selections[@"music"] isKindOfClass:NSString.class]) {
            settingsError(error, @"Missing music pack ID.");
            return nil;
        }
        if (![selections[@"music"] isEqual:@"original"]) {
            NSDictionary *tracks = [self loadAudio:selections[@"music"]
                                          category:@"music"
                                            preset:identifier
                                         directory:directory
                                        selections:selections
                                             error:error];
            if (!tracks) {
                return nil;
            }
            packs[selections[@"music"]] = tracks;
        }
        if (![selections[@"voices"] isKindOfClass:NSString.class]) {
            settingsError(error, @"Missing voice pack ID.");
            return nil;
        }
        if (![selections[@"voices"] isEqual:@"original"]) {
            NSDictionary *tracks = [self loadAudio:selections[@"voices"]
                                          category:@"voices"
                                            preset:identifier
                                         directory:directory
                                        selections:selections
                                             error:error];
            if (!tracks) {
                return nil;
            }
            voices[selections[@"voices"]] = tracks;
        }
        if (![selections[@"graphics"] isKindOfClass:NSString.class]) {
            settingsError(error, @"Missing graphics pack ID.");
            return nil;
        }
        if (![selections[@"graphics"] isEqual:@"original"]) {
            NSDictionary *labels = [self loadGraphics:selections[@"graphics"]
                                               preset:identifier
                                            directory:directory
                                           selections:selections
                                                error:error];
            if (!labels) {
                return nil;
            }
            graphics[selections[@"graphics"]] = labels;
        }
        presets[identifier] = selections;
    }
    self.presets = presets;
    self.musicPacks = packs;
    self.voicePacks = voices;
    self.graphicsPacks = graphics;
    [self selectPreset:@"original" error:NULL];
    return self;
}

- (BOOL)selectPreset:(NSString *)preset error:(NSError **)error {
    if ([preset isEqual:@"enhanced"] || [preset isEqual:@"remix"]) {
        preset = @"remastered"; /* Keep existing preset/CLI IDs compatible. */
    }
    NSDictionary *selections = preset ? self.presets[preset] : nil;
    if (!selections) {
        settingsError(error, @"Choose Original or Remastered.");
        return NO;
    }
    self.preset = preset;
    self.selections = selections;
    return YES;
}

/* The preset is a shortcut: it names the preset every row matches, or custom. */
- (void)setSelection:(NSString *)value forCategory:(NSString *)category {
    NSMutableDictionary *selections = [self.selections mutableCopy];
    selections[category] = value;
    self.selections = selections;
    self.preset = @"custom";
    for (NSString *preset in @[ @"original", @"remastered" ]) {
        if ([self.presets[preset] isEqual:selections]) {
            self.preset = preset;
        }
    }
}

- (NSDictionary *)selectionMusic {
    return self.musicTracks[@"music.selection"];
}

- (NSDictionary *)availableSelectionMusic {
    return self.availableMusicTracks[@"music.selection"];
}

- (NSDictionary *)musicTracks {
    return self.musicPacks[self.selections[@"music"]];
}

- (NSDictionary *)availableMusicTracks {
    return self.musicPacks[self.presets[@"remastered"][@"music"]];
}

- (BOOL)selectMusic:(NSString *)pack error:(NSError **)error {
    if (![pack isEqual:@"original"] && !self.musicPacks[pack]) {
        settingsError(error, @"Choose an available music pack.");
        return NO;
    }
    [self setSelection:pack forCategory:@"music"];
    return YES;
}

- (BOOL)selectVoices:(NSString *)pack error:(NSError **)error {
    if (![pack isEqual:@"original"] && !self.voicePacks[pack]) {
        settingsError(error, @"Choose an available voice pack.");
        return NO;
    }
    [self setSelection:pack forCategory:@"voices"];
    return YES;
}

- (BOOL)selectGraphics:(NSString *)pack error:(NSError **)error {
    if (![pack isEqual:@"original"] && !self.graphicsPacks[pack]) {
        settingsError(error, @"Choose available graphics.");
        return NO;
    }
    [self setSelection:pack forCategory:@"graphics"];
    return YES;
}

- (BOOL)selectViewport:(NSString *)viewport error:(NSError **)error {
    if ([viewport isEqual:@"glacius-16:9-poc"]) {
        viewport = @"flat-16:9-poc";
    }
    if (![viewport isEqual:@"original-4:3"] && ![viewport isEqual:@"flat-16:9-poc"]) {
        settingsError(error, @"Choose the original 4:3 or the flat-stage 16:9 viewport.");
        return NO;
    }
    [self setSelection:viewport forCategory:@"viewport"];
    return YES;
}

- (BOOL)selectStages:(NSString *)stages error:(NSError **)error {
    if (![@[ @"ki1", @"ki2", @"random" ] containsObject:stages]) {
        settingsError(error, @"Choose KI1, KI2 or random stages.");
        return NO;
    }
    [self setSelection:stages forCategory:@"stages"];
    return YES;
}

- (BOOL)selectGameplay:(NSString *)gameplay error:(NSError **)error {
    if (![gameplay isEqual:@"original"] && ![gameplay isEqual:@"enhanced"]) {
        settingsError(error, @"Choose original or enhanced gameplay.");
        return NO;
    }
    [self setSelection:gameplay forCategory:@"gameplay"];
    return YES;
}

- (KiPresentationSettings *)draft {
    KiPresentationSettings *draft = [KiPresentationSettings new];
    draft.presets = self.presets;
    draft.musicPacks = self.musicPacks;
    draft.voicePacks = self.voicePacks;
    draft.graphicsPacks = self.graphicsPacks;
    [draft applyDraft:self];
    return draft;
}

- (void)applyDraft:(KiPresentationSettings *)draft {
    self.preset = draft.preset;
    self.selections = draft.selections;
}

@end
