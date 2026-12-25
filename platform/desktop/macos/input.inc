static void connectControllers(void) {
    NSArray<GCController *> *connected = GCController.controllers;
    for (unsigned p = 0; p < 2; ++p) {
        if (pads[p] && ![connected containsObject:pads[p]]) {
            fprintf(stderr, "MAC_CONTROLLER disconnected player=%u\n", p + 1);
            pads[p] = nil;
            padReset[p] = false;
            padCoin[p] = false;
            padMenuHeld[p] = padSuppressed[p] = 0;
        }
    }
    for (GCController *controller in connected) {
        if (controller.extendedGamepad && controller != pads[0] && controller != pads[1]) {
            for (unsigned p = 0; p < 2; ++p) {
                if (!pads[p]) {
                    pads[p] = controller;
                    controller.playerIndex = p;
                    fprintf(stderr, "MAC_CONTROLLER connected player=%u vendor=%s category=%s\n",
                            p + 1, controller.vendorName.UTF8String,
                            controller.productCategory.UTF8String);
                    break;
                }
            }
        }
    }
}

/* The assignable inputs held on a pad, one bit per KiPadInput. */
static unsigned padInputs(GCExtendedGamepad *pad) {
    return (pad.buttonA.pressed ? 1u << KI_PAD_A : 0) | (pad.buttonB.pressed ? 1u << KI_PAD_B : 0) |
           (pad.buttonX.pressed ? 1u << KI_PAD_X : 0) | (pad.buttonY.pressed ? 1u << KI_PAD_Y : 0) |
           (pad.rightShoulder.pressed ? 1u << KI_PAD_RB : 0) |
           (pad.leftTrigger.pressed ? 1u << KI_PAD_LT : 0) |
           (pad.rightTrigger.pressed ? 1u << KI_PAD_RT : 0) |
           (pad.leftThumbstickButton.pressed ? 1u << KI_PAD_LS : 0) |
           (pad.rightThumbstickButton.pressed ? 1u << KI_PAD_RS : 0) |
           (pad.dpad.up.pressed ? 1u << KI_PAD_UP : 0) |
           (pad.dpad.down.pressed ? 1u << KI_PAD_DOWN : 0) |
           (pad.dpad.left.pressed ? 1u << KI_PAD_LEFT : 0) |
           (pad.dpad.right.pressed ? 1u << KI_PAD_RIGHT : 0);
}

static unsigned stickDirections(float x, float y) {
    return (x < -.4f ? 1 : 0) | (x > .4f ? 2 : 0) | (y > .4f ? 4 : 0) | (y < -.4f ? 8 : 0);
}

/* Menus move with the D-pad or the left stick, whatever the fight controls are. */
static unsigned controllerDirections(GCExtendedGamepad *pad) {
    float x = pad.dpad.xAxis.value, y = pad.dpad.yAxis.value;
    if (fabsf(x) < .25f) {
        x = pad.leftThumbstick.xAxis.value;
    }
    if (fabsf(y) < .25f) {
        y = pad.leftThumbstick.yAxis.value;
    }
    return stickDirections(x, y);
}

/* The left stick always moves; the player's assigned inputs add the rest. */
static unsigned controllerFightButtons(GCExtendedGamepad *pad, unsigned p) {
    return stickDirections(pad.leftThumbstick.xAxis.value, pad.leftThumbstick.yAxis.value) |
           ki_controls_pad(&ki_desktop.controls, p, padInputs(pad));
}

static void sampleInput(void) {
    for (unsigned p = 0; p < 2; ++p) {
        unsigned value = ki_desktop_keyboard(p);
        if (p == 0 &&
            (ki_desktop.localPicker || (ki_desktop.options.sessionEnabled &&
                                        ki_desktop.session.phase == KI_SESSION_INITIALS))) {
            value |= (ki_desktop.keys[123] ? 1u : 0) | (ki_desktop.keys[124] ? 2u : 0) |
                     (ki_desktop.keys[126] ? 4u : 0) | (ki_desktop.keys[125] ? 8u : 0);
        }
        GCExtendedGamepad *g = pads[p].extendedGamepad;
        if (g) {
            unsigned buttons = controllerFightButtons(g, p);
            padSuppressed[p] &= buttons;
            value |= buttons & ~padSuppressed[p];
            bool coin = g.buttonOptions.pressed;
            if (!ki_desktop.localPicker && ki_desktop.session.cabinet &&
                ki_desktop.session.phase != KI_SESSION_CREDITS && coin && !padCoin[p]) {
                ki_session_cabinet_input(&ki_desktop.session, 1u << p, 0);
            }
            padCoin[p] = coin;
        }
        ki_desktop.edges[p] |= value & ~ki_desktop.previous[p];
        ki_desktop.held[p] = ki_desktop.previous[p] = value;
    }
}
