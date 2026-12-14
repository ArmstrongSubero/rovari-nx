/****************************************************************************
 * apps/graphics/baodesk/desk.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * A small desktop for NuttX on the Dabao's VGA screen: drawing, input and
 * the pieces the desktop and its Lua apps share.
 *
 ****************************************************************************/

#ifndef __APPS_GRAPHICS_BAODESK_DESK_H
#define __APPS_GRAPHICS_BAODESK_DESK_H

#include <nuttx/config.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCR_W           640
#define SCR_H           480

/* One byte a pixel, RRGGBB, each 0 to 3 */

#define RGB(r, g, b)    ((uint8_t)(((r) << 4) | ((g) << 2) | (b)))

#define C_BLACK         RGB(0, 0, 0)
#define C_NAVY          RGB(0, 0, 1)
#define C_DKBLUE        RGB(0, 1, 2)
#define C_BLUE          RGB(0, 1, 3)
#define C_LTBLUE        RGB(1, 2, 3)
#define C_SKY           RGB(2, 3, 3)
#define C_DKGREY        RGB(1, 1, 1)
#define C_GREY          RGB(2, 2, 2)
#define C_WHITE         RGB(3, 3, 3)
#define C_RED           RGB(3, 0, 0)
#define C_DKRED         RGB(2, 0, 0)
#define C_ORANGE        RGB(3, 2, 0)
#define C_YELLOW        RGB(3, 3, 0)
#define C_GREEN         RGB(0, 3, 0)
#define C_DKGREEN       RGB(0, 2, 0)
#define C_TEAL          RGB(0, 2, 2)
#define C_PURPLE        RGB(2, 0, 2)
#define C_PINK          RGB(3, 1, 2)
#define C_BROWN         RGB(2, 1, 0)

/* The Baochip logo's colours, as near as 64 colours get */

#define C_BAO_B         RGB(1, 2, 2)
#define C_BAO_A         RGB(1, 2, 1)
#define C_BAO_O         RGB(2, 2, 1)
#define C_BAO_CHIP      RGB(1, 1, 1)
#define C_BAO_TEXT      RGB(1, 1, 1)

/* Keys: ASCII, or KEY_SPECIAL plus a HID usage */

#define KEY_SPECIAL     0x100
#define KEY_F1          (KEY_SPECIAL | 0x3a)
#define KEY_F2          (KEY_SPECIAL | 0x3b)
#define KEY_HOME        (KEY_SPECIAL | 0x4a)
#define KEY_PGUP        (KEY_SPECIAL | 0x4b)
#define KEY_DEL         (KEY_SPECIAL | 0x4c)
#define KEY_END         (KEY_SPECIAL | 0x4d)
#define KEY_PGDN        (KEY_SPECIAL | 0x4e)
#define KEY_RIGHT       (KEY_SPECIAL | 0x4f)
#define KEY_LEFT        (KEY_SPECIAL | 0x50)
#define KEY_DOWN        (KEY_SPECIAL | 0x51)
#define KEY_UP          (KEY_SPECIAL | 0x52)
#define KEY_ESC         0x1b
#define KEY_ENTER       '\n'
#define KEY_BS          0x7f

/* From the VGA console (arch/risc-v/src/bao1x/bao1x_vga.c) */

FAR uint8_t *bao1x_scr_fb(void);
void bao1x_scr_lock(void);
void bao1x_scr_unlock(void);
void bao1x_scr_arrow(bool on);
void bao1x_scr_mouse(FAR int *x, FAR int *y, FAR int *buttons);
void bao1x_scr_text(int x, int y, FAR const char *str, int fg, int bg,
                    int scale);
void bao1x_term_place(int x, int y, int cols, int rows, bool visible);
void bao1x_input_hooks(FAR int (*key)(int key),
                       FAR void (*mouse)(int x, int y, int buttons));
int bao1x_key_event(void);
void bao1x_key_flush(void);
void bao1x_term_input(FAR const char *buf, int n);

/* gfx.c: drawing straight into the frame. Hold the screen lock (gfx_begin
 * and gfx_end) while the mouse arrow is on.
 */

extern FAR uint8_t *g_fb;

void gfx_begin(void);
void gfx_end(void);
void gfx_pixel(int x, int y, uint8_t c);
void gfx_fill(int x, int y, int w, int h, uint8_t c);
void gfx_box(int x, int y, int w, int h, uint8_t c);
void gfx_line(int x0, int y0, int x1, int y1, uint8_t c);
void gfx_circle(int cx, int cy, int r, uint8_t c, bool filled);
void gfx_ring(int cx, int cy, int r_out, int r_in, uint8_t c);
void gfx_text(int x, int y, FAR const char *s, uint8_t fg, int bg,
              int scale);
int gfx_text_w(FAR const char *s, int scale);
void gfx_text_c(int cx, int y, FAR const char *s, uint8_t fg, int bg,
                int scale);
void gfx_dither(int x, int y, int w, int h, uint8_t a, uint8_t b);
void gfx_sprite(int x, int y, FAR const char *const *rows,
                FAR const uint8_t *pal, int scale);

/* Input shared by the desktop and its apps */

int desk_key(void);                     /* next key or -1 */
void desk_mouse(FAR int *x, FAR int *y, FAR int *buttons);
bool desk_keydown(int usage);           /* HID usage held */
void desk_keys_update(void);            /* drain raw key events */
bool desk_quit_asked(void);
void desk_quit_clear(void);
uint32_t desk_ms(void);

/* luascreen.c: runs a Lua app full screen; 0 when it ended normally */

int desk_run_lua_file(FAR const char *path, FAR char *err, int errlen);
int desk_run_lua_string(FAR const char *name, FAR const char *src,
                        FAR char *err, int errlen);
int desk_run_lua_buffer(FAR const char *name, FAR const char *src,
                        size_t len, FAR char *err, int errlen);

/* apps_builtin.c: the Lua apps built into the image */

struct desk_builtin_s
{
  FAR const char *name;
  FAR const char *src;
};

extern const struct desk_builtin_s g_desk_builtins[];
extern const int g_desk_nbuiltins;

#endif /* __APPS_GRAPHICS_BAODESK_DESK_H */
