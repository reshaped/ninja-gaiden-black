// binding lists for the menus, and the tests the menus make of the player's pad

#include "input/pad.h"
#include "menu/pad_bindings.h"

PadBinding menu_bindings_00[5] = {
#include "menu/pad_bindings/menu_bindings_00.inc"
};

PadBinding menu_bindings_01[5] = {
#include "menu/pad_bindings/menu_bindings_01.inc"
};

PadBinding menu_bindings_02[4] = {
#include "menu/pad_bindings/menu_bindings_02.inc"
};

PadBinding menu_bindings_03[3] = {
#include "menu/pad_bindings/menu_bindings_03.inc"
};

PadBinding menu_bindings_04[3] = {
#include "menu/pad_bindings/menu_bindings_04.inc"
};

PadBinding menu_bindings_05[3] = {
#include "menu/pad_bindings/menu_bindings_05.inc"
};

PadBinding menu_bindings_06[7] = {
#include "menu/pad_bindings/menu_bindings_06.inc"
};

PadBinding menu_bindings_07[3] = {
#include "menu/pad_bindings/menu_bindings_07.inc"
};

PadBinding menu_bindings_08[7] = {
#include "menu/pad_bindings/menu_bindings_08.inc"
};

PadBinding menu_bindings_09[5] = {
#include "menu/pad_bindings/menu_bindings_09.inc"
};

PadBinding menu_bindings_10[7] = {
#include "menu/pad_bindings/menu_bindings_10.inc"
};

PadBinding menu_bindings_11[3] = {
#include "menu/pad_bindings/menu_bindings_11.inc"
};

PadBinding menu_bindings_12[4] = {
#include "menu/pad_bindings/menu_bindings_12.inc"
};

PadBinding menu_bindings_13[2] = {
#include "menu/pad_bindings/menu_bindings_13.inc"
};

PadBinding menu_bindings_14[6] = {
#include "menu/pad_bindings/menu_bindings_14.inc"
};

PadBinding menu_bindings_15[4] = {
#include "menu/pad_bindings/menu_bindings_15.inc"
};

PadBinding menu_bindings_16[5] = {
#include "menu/pad_bindings/menu_bindings_16.inc"
};

PadBinding menu_bindings_17[7] = {
#include "menu/pad_bindings/menu_bindings_17.inc"
};

PadBinding menu_bindings_18[3] = {
#include "menu/pad_bindings/menu_bindings_18.inc"
};

PadBinding *menu_bindings[MENU_BINDING_KINDS] = {
#include "menu/pad_bindings/menu_bindings.inc"
};

PadBinding menu_alternate_bindings_00[5] = {
#include "menu/pad_bindings/menu_alternate_bindings_00.inc"
};

PadBinding menu_alternate_bindings_01[5] = {
#include "menu/pad_bindings/menu_alternate_bindings_01.inc"
};

PadBinding menu_alternate_bindings_02[4] = {
#include "menu/pad_bindings/menu_alternate_bindings_02.inc"
};

PadBinding menu_alternate_bindings_03[3] = {
#include "menu/pad_bindings/menu_alternate_bindings_03.inc"
};

PadBinding menu_alternate_bindings_04[3] = {
#include "menu/pad_bindings/menu_alternate_bindings_04.inc"
};

PadBinding menu_alternate_bindings_05[3] = {
#include "menu/pad_bindings/menu_alternate_bindings_05.inc"
};

PadBinding menu_alternate_bindings_06[7] = {
#include "menu/pad_bindings/menu_alternate_bindings_06.inc"
};

PadBinding menu_alternate_bindings_07[3] = {
#include "menu/pad_bindings/menu_alternate_bindings_07.inc"
};

PadBinding menu_alternate_bindings_08[7] = {
#include "menu/pad_bindings/menu_alternate_bindings_08.inc"
};

PadBinding menu_alternate_bindings_09[5] = {
#include "menu/pad_bindings/menu_alternate_bindings_09.inc"
};

PadBinding menu_alternate_bindings_10[7] = {
#include "menu/pad_bindings/menu_alternate_bindings_10.inc"
};

PadBinding menu_alternate_bindings_11[3] = {
#include "menu/pad_bindings/menu_alternate_bindings_11.inc"
};

PadBinding menu_alternate_bindings_12[4] = {
#include "menu/pad_bindings/menu_alternate_bindings_12.inc"
};

PadBinding menu_alternate_bindings_13[2] = {
#include "menu/pad_bindings/menu_alternate_bindings_13.inc"
};

PadBinding menu_alternate_bindings_14[6] = {
#include "menu/pad_bindings/menu_alternate_bindings_14.inc"
};

PadBinding menu_alternate_bindings_15[4] = {
#include "menu/pad_bindings/menu_alternate_bindings_15.inc"
};

PadBinding menu_alternate_bindings_16[5] = {
#include "menu/pad_bindings/menu_alternate_bindings_16.inc"
};

PadBinding menu_alternate_bindings_17[7] = {
#include "menu/pad_bindings/menu_alternate_bindings_17.inc"
};

PadBinding menu_alternate_bindings_18[3] = {
#include "menu/pad_bindings/menu_alternate_bindings_18.inc"
};

PadBinding *menu_alternate_bindings[MENU_BINDING_KINDS] = {
#include "menu/pad_bindings/menu_alternate_bindings.inc"
};

int pad_bindings_command(PadBinding *binding)
{
    int command = MENU_COMMAND_NONE;
    while (binding->command != MENU_COMMAND_NONE) {
        if (binding->command != MENU_COMMAND_AND &&
            menu_button_test_and_hold_back(binding->button, binding->mode)) {
            command = binding->command;
            binding++;
            while (binding->command == MENU_COMMAND_AND) {
                if (!menu_button_test_and_hold_back(binding->button,
                                                    binding->mode)) {
                    command = MENU_COMMAND_NONE;
                    break;
                }
                binding++;
            }
            if (command != MENU_COMMAND_NONE) {
                break;
            }
        } else {
            binding++;
        }
    }
    return command;
}

// test the requested button on the player's pad in the given mode
#define BUTTON_TEST(bit)                                                       \
    if (mode == MENU_BUTTON_HELD) {                                            \
        result = pads[player_pads[0]].held & (bit);                            \
    } else if (mode == MENU_BUTTON_PRESSED) {                                  \
        result = pads[player_pads[0]].pressed & (bit);                         \
    } else {                                                                   \
        result = pads[player_pads[0]].repeated & (bit);                        \
    }

// a repeated direction suppresses the other five inputs on its axis
//
// @bug logic: suppression always uses port 0, even for a player on a
// different port
#define DIRECTION_TEST(bit, index_0, index_1, index_2, index_3, index_4)       \
    if (mode == MENU_BUTTON_HELD) {                                            \
        result = pads[player_pads[0]].held & (bit);                            \
    } else if (mode == MENU_BUTTON_PRESSED) {                                  \
        result = pads[player_pads[0]].pressed & (bit);                         \
    } else {                                                                   \
        result = pads[player_pads[0]].repeated & (bit);                        \
        if (result) {                                                          \
            pads[0].repeat.wait[index_0] = pads[0].repeat.delay;               \
            pads[0].repeat.wait[index_1] = pads[0].repeat.delay;               \
            pads[0].repeat.wait[index_2] = pads[0].repeat.delay;               \
            pads[0].repeat.wait[index_3] = pads[0].repeat.delay;               \
            pads[0].repeat.wait[index_4] = pads[0].repeat.delay;               \
        }                                                                      \
    }

int menu_button_test_and_hold_back(int button, int mode)
{
    int result = 0;
    switch (button) {
    case PAD_DOWN:
        DIRECTION_TEST(PAD_DOWN, PAD_INDEX_UP, PAD_INDEX_LEFT_STICK_UP,
                       PAD_INDEX_LEFT_STICK_DOWN, PAD_INDEX_RIGHT_STICK_UP,
                       PAD_INDEX_RIGHT_STICK_DOWN);
        break;
    case PAD_UP:
        DIRECTION_TEST(PAD_UP, PAD_INDEX_DOWN, PAD_INDEX_LEFT_STICK_UP,
                       PAD_INDEX_LEFT_STICK_DOWN, PAD_INDEX_RIGHT_STICK_UP,
                       PAD_INDEX_RIGHT_STICK_DOWN);
        break;
    case PAD_RIGHT:
        DIRECTION_TEST(PAD_RIGHT, PAD_INDEX_LEFT, PAD_INDEX_LEFT_STICK_LEFT,
                       PAD_INDEX_LEFT_STICK_RIGHT, PAD_INDEX_RIGHT_STICK_LEFT,
                       PAD_INDEX_RIGHT_STICK_RIGHT);
        break;
    case PAD_LEFT:
        DIRECTION_TEST(PAD_LEFT, PAD_INDEX_RIGHT, PAD_INDEX_LEFT_STICK_LEFT,
                       PAD_INDEX_LEFT_STICK_RIGHT, PAD_INDEX_RIGHT_STICK_LEFT,
                       PAD_INDEX_RIGHT_STICK_RIGHT);
        break;
    case PAD_START:
        BUTTON_TEST(PAD_START);
        break;
    case PAD_BACK:
        BUTTON_TEST(PAD_BACK);
        break;
    case PAD_B:
        BUTTON_TEST(PAD_B);
        break;
    case PAD_A:
        BUTTON_TEST(PAD_A);
        break;
    case PAD_X:
        BUTTON_TEST(PAD_X);
        break;
    case PAD_BLACK:
        BUTTON_TEST(PAD_BLACK);
        break;
    case PAD_Y:
        BUTTON_TEST(PAD_Y);
        break;
    case PAD_WHITE:
        BUTTON_TEST(PAD_WHITE);
        break;
    case PAD_RIGHT_TRIGGER:
        BUTTON_TEST(PAD_RIGHT_TRIGGER);
        break;
    case PAD_LEFT_TRIGGER:
        BUTTON_TEST(PAD_LEFT_TRIGGER);
        break;
    case PAD_LEFT_STICK_UP:
        DIRECTION_TEST(PAD_LEFT_STICK_UP, PAD_INDEX_UP, PAD_INDEX_DOWN,
                       PAD_INDEX_LEFT_STICK_DOWN, PAD_INDEX_RIGHT_STICK_UP,
                       PAD_INDEX_RIGHT_STICK_DOWN);
        break;
    case PAD_LEFT_STICK_LEFT:
        DIRECTION_TEST(PAD_LEFT_STICK_LEFT, PAD_INDEX_LEFT, PAD_INDEX_RIGHT,
                       PAD_INDEX_LEFT_STICK_RIGHT, PAD_INDEX_RIGHT_STICK_LEFT,
                       PAD_INDEX_RIGHT_STICK_RIGHT);
        break;
    case PAD_LEFT_STICK_DOWN:
        DIRECTION_TEST(PAD_LEFT_STICK_DOWN, PAD_INDEX_UP, PAD_INDEX_DOWN,
                       PAD_INDEX_LEFT_STICK_UP, PAD_INDEX_RIGHT_STICK_UP,
                       PAD_INDEX_RIGHT_STICK_DOWN);
        break;
    case PAD_LEFT_STICK_RIGHT:
        DIRECTION_TEST(PAD_LEFT_STICK_RIGHT, PAD_INDEX_LEFT, PAD_INDEX_RIGHT,
                       PAD_INDEX_LEFT_STICK_LEFT, PAD_INDEX_RIGHT_STICK_LEFT,
                       PAD_INDEX_RIGHT_STICK_RIGHT);
        break;
    case PAD_RIGHT_STICK_DOWN:
        DIRECTION_TEST(PAD_RIGHT_STICK_DOWN, PAD_INDEX_UP, PAD_INDEX_DOWN,
                       PAD_INDEX_LEFT_STICK_UP, PAD_INDEX_LEFT_STICK_DOWN,
                       PAD_INDEX_RIGHT_STICK_UP);
        break;
    case PAD_RIGHT_STICK_UP:
        DIRECTION_TEST(PAD_RIGHT_STICK_UP, PAD_INDEX_UP, PAD_INDEX_DOWN,
                       PAD_INDEX_LEFT_STICK_UP, PAD_INDEX_LEFT_STICK_DOWN,
                       PAD_INDEX_RIGHT_STICK_DOWN);
        break;
    case PAD_RIGHT_STICK_LEFT:
        DIRECTION_TEST(PAD_RIGHT_STICK_LEFT, PAD_INDEX_LEFT, PAD_INDEX_RIGHT,
                       PAD_INDEX_LEFT_STICK_LEFT, PAD_INDEX_LEFT_STICK_RIGHT,
                       PAD_INDEX_RIGHT_STICK_RIGHT);
        break;
    case PAD_RIGHT_STICK_RIGHT:
        DIRECTION_TEST(PAD_RIGHT_STICK_RIGHT, PAD_INDEX_LEFT, PAD_INDEX_RIGHT,
                       PAD_INDEX_LEFT_STICK_LEFT, PAD_INDEX_LEFT_STICK_RIGHT,
                       PAD_INDEX_RIGHT_STICK_LEFT);
        break;
    }
    return result;
}
