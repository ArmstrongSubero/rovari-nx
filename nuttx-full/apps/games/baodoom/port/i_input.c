/*
 * apps/games/baodoom/port/i_input.c
 *
 * Keyboard and mouse for RP2040 Doom on NuttX. TranslateKey, the shift
 * table and GetTypedChar come from RP2040 Doom's src/pico/i_input.c
 * (Copyright (c) 2022 Graham Sanderson, GPL-2.0-or-later); the rest is by
 * Armstrong Subero, 2026. Keys come as HID usages from the Dabao's USB
 * keyboard driver, with every press and release; the left mouse button
 * fires and the right one opens doors.
 */

#include "doomport.h"
#include "doomkeys.h"
#include "doomtype.h"
#include "d_event.h"
#include "i_input.h"
#include "i_system.h"
#include "i_video.h"
#include "m_config.h"

int bao1x_key_event(void);
void bao1x_scr_mouse(int *x, int *y, int *buttons);

extern int8_t at_exit_screen;
extern uint8_t *exit_screen_kb_buffer_80;
void handle_exit_key_down(int scancode, bool shift, uint8_t *kb_buffer,
                          int kb_len);

int novert = 0;
static boolean text_input_enabled = true;

enum {
    SDL_SCANCODE_SPACE = 44,
    SDL_SCANCODE_LCTRL = 224,
    SDL_SCANCODE_LSHIFT = 225,
    SDL_SCANCODE_LALT = 226,
    SDL_SCANCODE_LGUI = 227,
    SDL_SCANCODE_RCTRL = 228,
    SDL_SCANCODE_RSHIFT = 229,
    SDL_SCANCODE_RALT = 230,
    SDL_SCANCODE_RGUI = 231,
};

static const int scancode_translate_table[] = SCANCODE_TO_KEYS_ARRAY;

// Lookup table for mapping ASCII characters to their equivalent when
// shift is pressed on a US layout keyboard. This is the original table
// as found in the Doom sources, comments and all.
static const char shiftxform[] =
        {
                0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10,
                11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
                21, 22, 23, 24, 25, 26, 27, 28, 29, 30,
                31, ' ', '!', '"', '#', '$', '%', '&',
                '"', // shift-'
                '(', ')', '*', '+',
                '<', // shift-,
                '_', // shift--
                '>', // shift-.
                '?', // shift-/
                ')', // shift-0
                '!', // shift-1
                '@', // shift-2
                '#', // shift-3
                '$', // shift-4
                '%', // shift-5
                '^', // shift-6
                '&', // shift-7
                '*', // shift-8
                '(', // shift-9
                ':',
                ':', // shift-;
                '<',
                '+', // shift-=
                '>', '?', '@',
                'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N',
                'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
                '[', // shift-[
                '!', // shift-backslash - OH MY GOD DOES WATCOM SUCK
                ']', // shift-]
                '"', '_',
                '\'', // shift-`
                'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N',
                'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
                '{', '|', '}', '~', 127
        };

// If true, I_StartTextInput() has been called, and we are populating
// the data3 field of ev_keydown events.

int TranslateKey(int scancode)
{
    switch (scancode)
    {
        case SDL_SCANCODE_LCTRL:
        case SDL_SCANCODE_RCTRL:
            return KEY_RCTRL;

        case SDL_SCANCODE_LSHIFT:
        case SDL_SCANCODE_RSHIFT:
            return KEY_RSHIFT;

        case SDL_SCANCODE_LALT:
            return KEY_LALT;

        case SDL_SCANCODE_RALT:
            return KEY_RALT;

        default:
            if (scancode >= 0 && scancode < arrlen(scancode_translate_table))
            {
                return scancode_translate_table[scancode];
            }
            else
            {
                return 0;
            }
    }
}

// Get the localized version of the key press. This takes into account the
// keyboard layout, but does not apply any changes due to modifiers, (eg.
// shift-, alt-, etc.)
static int GetLocalizedKey(int scancode)
{
    // When using Vanilla mapping, we just base everything off the scancode
    // and always pretend the user is using a US layout keyboard.
    if (vanilla_keyboard_mapping)
    {
        return TranslateKey(scancode);
    }
    else
    {
        assert(false); return 0;
//        int result = sym->sym;
//
//        if (result < 0 || result >= 128)
//        {
//            result = 0;
//        }
//
//        return sym_<result;
    }
}

// Get the equivalent ASCII (Unicode?) character for a keypress.
int GetTypedChar(int scancode, boolean shiftdown)
{
    // We only return typed characters when entering text, after
    // I_StartTextInput() has been called. Otherwise we return nothing.
    if (!text_input_enabled)
    {
        return 0;
    }

    // If we're strictly emulating Vanilla, we should always act like
    // we're using a US layout keyboard (in ev_keydown, data1=data2).
    // Otherwise we should use the native key mapping.
    if (vanilla_keyboard_mapping)
    {
        int result = TranslateKey(scancode);

        // If shift is held down, apply the original uppercase
        // translation table used under DOS.
        if (shiftdown
            && result >= 0 && result < arrlen(shiftxform))
        {
            result = shiftxform[result];
        }

        return result;
    }
    else
    {
    }
    return 0;
}

static bool shift_down;

static void key_down(int scancode)
{
    event_t event;

    if (scancode == SDL_SCANCODE_LSHIFT || scancode == SDL_SCANCODE_RSHIFT) {
        shift_down = true;
    }
    if (at_exit_screen) {
        handle_exit_key_down(scancode, shift_down, exit_screen_kb_buffer_80, 80);
        return;
    }
    event.type = ev_keydown;
    event.data1 = TranslateKey(scancode);
    event.data2 = GetLocalizedKey(scancode);
    event.data3 = GetTypedChar(scancode, shift_down);
    if (event.data1 != 0) {
        D_PostEvent(&event);
    }
}

static void key_up(int scancode)
{
    event_t event;

    if (scancode == SDL_SCANCODE_LSHIFT || scancode == SDL_SCANCODE_RSHIFT) {
        shift_down = false;
    }
    event.type = ev_keyup;
    event.data1 = TranslateKey(scancode);
    event.data2 = 0;
    event.data3 = 0;
    if (event.data1 != 0) {
        D_PostEvent(&event);
    }
}

void I_StartTextInput(int x1, int y1, int x2, int y2)
{
    text_input_enabled = true;
}

void I_StopTextInput(void)
{
    text_input_enabled = false;
}

void I_BindInputVariables(void)
{
}

void I_InputInit(void)
{
}

void I_GetEventTimeout(int key_timeout)
{
    static int last_buttons;
    int ev;
    int x, y, b;

    while ((ev = bao1x_key_event()) >= 0) {
        if (ev & 0x100) {
            key_down(ev & 0xff);
        } else {
            key_up(ev & 0xff);
        }
    }

    bao1x_scr_mouse(&x, &y, &b);
    if ((b ^ last_buttons) & 1) {
        (b & 1) ? key_down(SDL_SCANCODE_RCTRL) : key_up(SDL_SCANCODE_RCTRL);
    }
    if ((b ^ last_buttons) & 2) {
        (b & 2) ? key_down(SDL_SCANCODE_SPACE) : key_up(SDL_SCANCODE_SPACE);
    }
    last_buttons = b;
}

void I_GetEvent(void)
{
    I_GetEventTimeout(0);
}
