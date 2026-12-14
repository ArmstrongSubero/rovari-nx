/****************************************************************************
 * apps/graphics/baodesk/desktop.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * The desktop: a boot animation, a launcher of icons driven by the USB
 * mouse and keyboard, a terminal window running the NuttX shell, a file
 * browser for the USB drive, and Lua apps (built in, and any .lua file in
 * /mnt/apps on the drive). F1 always comes back to the launcher.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include <nuttx/irq.h>

#include "desk.h"

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

#define DESK_NAME       CONFIG_GRAPHICS_BAODESK_NAME

#define BAR_H           28
#define FOOT_Y          452

#define GRID_X          20
#define GRID_Y          52
#define CELL_W          120
#define CELL_H          122
#define GRID_COLS       5
#define GRID_ROWS       3

#define WIN_X           12
#define WIN_Y           36
#define WIN_W           616
#define WIN_H           412
#define TITLE_H         20

#define TERM_X          (WIN_X + 4)
#define TERM_Y          (WIN_Y + TITLE_H + 2)
#define TERM_COLS       76
#define TERM_ROWS       24

#define MAX_ICONS       (GRID_COLS * GRID_ROWS)
#define MAX_FILES       128
#define LIST_ROWS       18
#define VIEW_COLS       74
#define VIEW_ROWS       22
#define VIEW_MAX        (64 * 1024)

#define MOUNTPT         "/mnt"
#define APPDIR          "/mnt/apps"

#define APPSTORE        0x603a0000u
#define APPSLOT         0x4000u
#define APPSLOTS        14
#define APPMAX          (APPSLOT - 32u)

/****************************************************************************
 * Private Types
 ****************************************************************************/

enum mode_e
{
  M_BOOT,
  M_DESK,
  M_TERM,
  M_FILES,
  M_VIEW,
  M_APP,
  M_ABOUT
};

enum icon_e
{
  I_TERM,
  I_FILES,
  I_ABOUT,
  I_LUA,
  I_SCRIPT,
  I_DOOM,
  I_SAVED,
  I_REPL
};

struct icon_s
{
  int kind;
  char name[24];
  int builtin;                  /* index in g_desk_builtins */
  char path[64];                /* a script on the drive */
};

struct entry_s
{
  char name[40];
  bool dir;
  uint32_t size;
};

/****************************************************************************
 * Private Data
 ****************************************************************************/

static volatile int g_mode = M_BOOT;
static volatile bool g_quit;

static int g_kq[64];
static volatile int g_kh;
static volatile int g_kt;

static volatile int g_mx = SCR_W / 2;
static volatile int g_my = SCR_H / 2;
static volatile int g_mb;
static int g_clicks[16][2];
static volatile int g_ch;
static volatile int g_ct;

static bool g_held[256];

static struct icon_s g_icons[MAX_ICONS];
static int g_nicons;
static int g_sel;

static char g_cwd[128] = MOUNTPT;
static struct entry_s g_files[MAX_FILES];
static int g_nfiles;
static int g_fsel;
static int g_ftop;
static bool g_mounted;
static char g_msg[80];

static FAR char *g_view;
static int g_viewlen;
static int g_vtop;
static char g_vname[48];

/* 16x16 icons; palettes below */

static const char *const g_art_term[] =
{
  "................",
  ".aaaaaaaaaaaaaa.",
  ".abbbbbbbbbbbba.",
  ".abccbbbbbbbbba.",
  ".abbccbbbbbbbba.",
  ".abbbccbbbbbbba.",
  ".abbccbbbbbbbba.",
  ".abccbbddddbbba.",
  ".abbbbbbbbbbbba.",
  ".abbbbbbbbbbbba.",
  ".aaaaaaaaaaaaaa.",
  "......aaaa......",
  "....aaaaaaaa....",
  "................",
  "................",
  "................",
  NULL
};

static const char *const g_art_files[] =
{
  "................",
  "................",
  ".aaaaa..........",
  ".abbbba.........",
  ".abbbbbaaaaaaaa.",
  ".acccccccccccca.",
  ".acbbbbbbbbbbca.",
  ".acbbbbbbbbbbca.",
  ".acbbbbbbbbbbca.",
  ".acbbbbbbbbbbca.",
  ".acbbbbbbbbbbca.",
  ".acbbbbbbbbbbca.",
  ".acccccccccccca.",
  ".aaaaaaaaaaaaaa.",
  "................",
  "................",
  NULL
};

static const char *const g_art_about[] =
{
  "................",
  ".....aaaaaa.....",
  "...aabbbbbbaa...",
  "..abbbbccbbbba..",
  "..abbbbccbbbba..",
  ".abbbbbbbbbbbba.",
  ".abbbbcccbbbbba.",
  ".abbbbbccbbbbba.",
  ".abbbbbccbbbbba.",
  ".abbbbbccbbbbba.",
  ".abbbbbccbbbbba.",
  "..abbbccccbbba..",
  "..abbbbbbbbbba..",
  "...aabbbbbbaa...",
  ".....aaaaaa.....",
  "................",
  NULL
};

static const char *const g_art_snake[] =
{
  "aaaaaaaaaaaaaaaa",
  "aaaaaaaaaaaaaaaa",
  "aabbbbbbbbbbaaaa",
  "aabbbbbbbbbbaaaa",
  "aabbaaaaaaaaaaaa",
  "aabbaaaaaaaaaaaa",
  "aabbbbbbbbbbbbaa",
  "aabbbbbbbbbbbbaa",
  "aaaaaaaaaaaabbaa",
  "aaaaaaaaaaaabbaa",
  "aacaaaaaaaaabbaa",
  "aaaaaaaccbbbbbaa",
  "aaaaaaaccbbbbbaa",
  "aaaaaaaaaaaaaaaa",
  "aaaaaaaaaaaaaaaa",
  "aaaaaaaaaaaaaaaa",
  NULL
};

static const char *const g_art_breakout[] =
{
  "aaaaaaaaaaaaaaaa",
  "abbbcbbbcbbbcbba",
  "abbbcbbbcbbbcbba",
  "adddcdddcdddcdda",
  "adddcdddcdddcdda",
  "aeeecaaacaeecaea",
  "aeeecaaacaeecaea",
  "aaaaaaaaaaaaaaaa",
  "aaaaaaaaaaaaaaaa",
  "aaaaaaaffaaaaaaa",
  "aaaaaaaffaaaaaaa",
  "aaaaaaaaaaaaaaaa",
  "aaaaaaaaaaaaaaaa",
  "aaaaafffffffaaaa",
  "aaaaafffffffaaaa",
  "aaaaaaaaaaaaaaaa",
  NULL
};

static const char *const g_art_paint[] =
{
  "................",
  "....aaaaaaa.....",
  "..aabbbbbbbaa...",
  ".abbccbbddbbba..",
  ".abbccbbddbbbba.",
  "abbbbbbbbbbbbba.",
  "abeebbbbbbbbbba.",
  "abeebbbbbaaabba.",
  "abbbbbbbba..aba.",
  "abffbbbbba..aba.",
  ".abffbbbbbaaba..",
  ".abbbbbbbbbbba..",
  "..aabbbbbbbaa...",
  "....aaaaaaa.....",
  "................",
  "................",
  NULL
};

static const char *const g_art_stars[] =
{
  "aaaaaaaaaaaaaaaa",
  "aaaaaaaaaaaabaaa",
  "aacaaaaaaaaaaaaa",
  "aaaaaaaaaaaaaaaa",
  "aaaaaaabaaaaaaaa",
  "aaaaaabbbaaaacaa",
  "aaaaaaabaaaaaaaa",
  "aaaaaaaaaaaaaaaa",
  "aaaacaaaaaaaaaaa",
  "aaaaaaaaaaabaaaa",
  "aaaaaaaaaabbbaaa",
  "aabaaaaaaaabaaaa",
  "aaaaaaaaaaaaaaaa",
  "aaaaaacaaaaaaaca",
  "aaaaaaaaaaaaaaaa",
  "aaaaaaaaaaaaaaaa",
  NULL
};

static const char *const g_art_script[] =
{
  "................",
  "..aaaaaaaaaa....",
  "..abbbbbbbbaa...",
  "..abccccbbbaba..",
  "..abbbbbbbbaaaa.",
  "..abccccccbbbba.",
  "..abbbbbbbbbbba.",
  "..abcccccbbbbba.",
  "..abbbbbbbbbbba.",
  "..abccccccccbba.",
  "..abbbbbbbbbbba.",
  "..abcccbbbbbbba.",
  "..abbbbbbbbbbba.",
  "..aaaaaaaaaaaaa.",
  "................",
  "................",
  NULL
};

static const char *const g_art_lua[] =
{
  "................",
  ".....aaaaaa.....",
  "...aaaaaaaaaa...",
  "..aaaaaaaaaaaa..",
  "..abbaaaaaaaaa..",
  ".aabbaaaaaaaaaa.",
  ".aabbaaaaaaaaaa.",
  ".aabbaaaaaacaaa.",
  ".aabbaaaaacccaa.",
  ".aabbaaaaaacaaa.",
  ".aabbbbbbaaaaaa.",
  "..abbbbbbaaaaa..",
  "..aaaaaaaaaaaa..",
  "...aaaaaaaaaa...",
  ".....aaaaaa.....",
  "................",
  NULL
};

static const uint8_t g_pal_lua[] =
{
  C_BLUE, C_WHITE, C_YELLOW
};

static const char *const g_art_doom[] =
{
  "................",
  "....aaaaaaaa....",
  "...abbbbbbbba...",
  "..abbbbbbbbbba..",
  "..abbbbbbbbbba..",
  ".abccbbbbbbccba.",
  ".abcddbbbbddcba.",
  ".abccbbbbbbccba.",
  ".abbbbbccbbbbba.",
  "..abbbbccbbbba..",
  "..abbbbbbbbbba..",
  "...abebebebea...",
  "...aebebebeba...",
  "....aaaaaaaa....",
  "................",
  "................",
  NULL
};

static const uint8_t g_pal_doom[] =
{
  C_DKRED, C_GREY, C_BLACK, C_RED, C_WHITE
};

static const uint8_t g_pal_term[] =
{
  C_GREY, C_BLACK, C_GREEN, C_WHITE
};

static const uint8_t g_pal_files[] =
{
  C_BROWN, C_ORANGE, C_YELLOW
};

static const uint8_t g_pal_about[] =
{
  C_DKBLUE, C_LTBLUE, C_WHITE
};

static const uint8_t g_pal_snake[] =
{
  C_BLACK, C_GREEN, C_RED
};

static const uint8_t g_pal_breakout[] =
{
  C_BLACK, C_RED, C_DKGREY, C_ORANGE, C_YELLOW, C_WHITE
};

static const uint8_t g_pal_paint[] =
{
  C_BROWN, C_ORANGE, C_RED, C_BLUE, C_GREEN, C_PURPLE
};

static const uint8_t g_pal_stars[] =
{
  C_BLACK, C_WHITE, C_SKY
};

static const uint8_t g_pal_script[] =
{
  C_GREY, C_WHITE, C_DKGREY
};

/****************************************************************************
 * Input
 ****************************************************************************/

static void kq_push(int key)
{
  int next = (g_kh + 1) % 64;

  if (next != g_kt)
    {
      g_kq[g_kh] = key;
      g_kh = next;
    }
}

static int key_hook(int key)
{
  switch (g_mode)
    {
      case M_TERM:
        if (key == KEY_F1)
          {
            kq_push(key);
            return 1;
          }

        return 0;

      case M_APP:
        if (key == KEY_F1)
          {
            g_quit = true;
            return 1;
          }

        kq_push(key);
        return 1;

      case M_BOOT:
        return 1;

      default:
        kq_push(key);
        return 1;
    }
}

static volatile bool g_rclick;
static volatile int g_rx;
static volatile int g_ry;

static void mouse_hook(int x, int y, int buttons)
{
  if ((buttons & 2) && !(g_mb & 2))
    {
      g_rx = x;
      g_ry = y;
      g_rclick = true;
    }

  if ((buttons & 1) && !(g_mb & 1))
    {
      int next = (g_ch + 1) % 16;

      if (next != g_ct)
        {
          g_clicks[g_ch][0] = x;
          g_clicks[g_ch][1] = y;
          g_ch = next;
        }
    }

  g_mx = x;
  g_my = y;
  g_mb = buttons;
}

int desk_key(void)
{
  int key = -1;

  if (g_kt != g_kh)
    {
      key = g_kq[g_kt];
      g_kt = (g_kt + 1) % 64;
    }

  return key;
}

static bool desk_rclick(FAR int *x, FAR int *y)
{
  if (!g_rclick)
    {
      return false;
    }

  g_rclick = false;
  *x = g_rx;
  *y = g_ry;
  return true;
}

static bool desk_click(FAR int *x, FAR int *y)
{
  if (g_ct == g_ch)
    {
      return false;
    }

  *x = g_clicks[g_ct][0];
  *y = g_clicks[g_ct][1];
  g_ct = (g_ct + 1) % 16;
  return true;
}

void desk_mouse(FAR int *x, FAR int *y, FAR int *buttons)
{
  *x = g_mx;
  *y = g_my;
  *buttons = g_mb;
}

void desk_keys_update(void)
{
  int ev;

  while ((ev = bao1x_key_event()) >= 0)
    {
      g_held[ev & 0xff] = (ev & 0x100) != 0;
    }
}

bool desk_keydown(int usage)
{
  return usage >= 0 && usage < 256 && g_held[usage];
}

bool desk_quit_asked(void)
{
  return g_quit;
}

void desk_quit_clear(void)
{
  g_quit = false;
}

uint32_t desk_ms(void)
{
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void flush_input(void)
{
  g_rclick = false;
  g_kt = g_kh;
  g_ct = g_ch;
  bao1x_key_flush();
  memset(g_held, 0, sizeof(g_held));
}

/****************************************************************************
 * The Baochip logo, drawn for the "powered by" credit
 ****************************************************************************/

/* size is the height of one letter cell; step 0 to 4 grows it in */

static void bao_letter(int which, int x, int y, int size, int grow)
{
  int r = size * 3 / 8 * grow / 4;
  int t = size / 7 + 1;
  int cx = x + size / 2;
  int cy = y + size * 5 / 8;

  if (grow <= 0)
    {
      return;
    }

  switch (which)
    {
      case 0:                   /* b */
        gfx_ring(cx, cy, r, r - t, C_BAO_B);
        gfx_fill(cx - r, cy - size * 5 / 8 * grow / 4, t,
                 size * 5 / 8 * grow / 4 + 1, C_BAO_B);
        break;

      case 1:                   /* a */
        gfx_ring(cx, cy, r, r - t, C_BAO_A);
        gfx_fill(cx + r - t + 1, cy - r, t, 2 * r + 1, C_BAO_A);
        break;

      case 2:                   /* the chip */
        {
          int s = size * 5 / 8 * grow / 4;
          int i;

          gfx_fill(cx - s / 2, cy - s / 2, s, s, C_BAO_CHIP);
          for (i = 0; i < s; i += 4)
            {
              gfx_fill(cx - s / 2 + i, cy - s / 2 - 3, 2, 2, C_GREY);
              gfx_fill(cx - s / 2 + i, cy + s / 2 + 1, 2, 2, C_GREY);
              gfx_fill(cx - s / 2 - 3, cy - s / 2 + i, 2, 2, C_GREY);
              gfx_fill(cx + s / 2 + 1, cy - s / 2 + i, 2, 2, C_GREY);
            }
        }
        break;

      case 3:                   /* o */
        gfx_ring(cx, cy, r, r - t, C_BAO_O);
        break;
    }
}

static void bao_logo(int x, int y, int size, int step, bool text)
{
  int i;

  for (i = 0; i < 4; i++)
    {
      int g = step - i * 2;

      g = g < 0 ? 0 : g > 4 ? 4 : g;
      bao_letter(i, x + (i & 1) * size, y + (i >> 1) * size, size, g);
    }

  if (text)
    {
      gfx_text_c(x + size, y + 2 * size + 4, "baochip", C_GREY, -1, 2);
    }
}

/****************************************************************************
 * Boot animation
 ****************************************************************************/

static void boot_animation(void)
{
  static const uint8_t ramp[] =
  {
    C_NAVY, C_DKBLUE, C_BLUE, C_LTBLUE, C_SKY, C_WHITE
  };

  FAR const char *name = DESK_NAME;
  int n = strlen(name);
  int scale = 6;
  int tw = n * 8 * scale;
  int tx = (SCR_W - tw) / 2;
  int ty = 70;
  int f;

  gfx_begin();
  gfx_fill(0, 0, SCR_W, SCR_H, C_BLACK);
  gfx_end();

  /* the name, letter by letter, each fading up to white */

  for (f = 0; f < n + 6; f++)
    {
      int i;

      gfx_begin();
      for (i = 0; i < n && i <= f; i++)
        {
          int k = f - i;
          char ch[2];

          ch[0] = name[i];
          ch[1] = 0;
          gfx_text(tx + i * 8 * scale, ty, ch,
                   ramp[k > 5 ? 5 : k], C_BLACK, scale);
        }

      gfx_end();
      usleep(50000);
    }

  /* a line drawn out under it */

  for (f = 0; f <= 16; f++)
    {
      gfx_begin();
      gfx_fill(SCR_W / 2 - f * tw / 32, ty + 16 * scale + 6,
               f * tw / 16, 3, C_LTBLUE);
      gfx_end();
      usleep(20000);
    }

  gfx_begin();
  gfx_text_c(SCR_W / 2, ty + 16 * scale + 18, "a desktop for Apache NuttX",
             C_GREY, -1, 1);
  gfx_text_c(SCR_W / 2, 262, "powered by", C_GREY, -1, 1);
  gfx_end();

  /* the logo, piece by piece */

  for (f = 0; f <= 10; f++)
    {
      gfx_begin();
      gfx_fill(SCR_W / 2 - 50, 280, 100, 100, C_BLACK);
      bao_logo(SCR_W / 2 - 44, 280, 44, f, false);
      gfx_end();
      usleep(60000);
    }

  gfx_begin();
  bao_logo(SCR_W / 2 - 44, 280, 44, 10, true);
  gfx_text_c(SCR_W / 2, 456, "Baochip logo shown to credit the chip this "
             "runs on. Not a Baochip product.", C_DKGREY, -1, 1);
  gfx_end();

  /* a bar while the USB devices come up */

  for (f = 0; f <= 40; f++)
    {
      gfx_begin();
      gfx_box(SCR_W / 2 - 122, 426, 244, 12, C_DKGREY);
      gfx_fill(SCR_W / 2 - 120, 428, f * 6, 8, C_LTBLUE);
      gfx_end();
      usleep(40000);
    }

  usleep(300000);

  /* blinds down to the desktop */

  for (f = 0; f < 8; f++)
    {
      int y;

      gfx_begin();
      for (y = 0; y < SCR_H; y += 16)
        {
          gfx_fill(0, y, SCR_W, f * 2 + 2, C_NAVY);
        }

      gfx_end();
      usleep(30000);
    }
}

/****************************************************************************
 * Drawing the desktop
 ****************************************************************************/

static void draw_wallpaper(int x, int y, int w, int h)
{
  gfx_dither(x, y, w, h, C_NAVY, C_DKBLUE);
}

static void draw_bar(void)
{
  char buf[40];
  uint32_t s = desk_ms() / 1000;

  gfx_fill(0, 0, SCR_W, BAR_H, C_DKGREY);
  gfx_fill(0, BAR_H - 2, SCR_W, 2, C_LTBLUE);
  gfx_text(10, 6, DESK_NAME, C_WHITE, -1, 1);
  gfx_text(10 + gfx_text_w(DESK_NAME, 1) + 12, 6, "NuttX on the Baochip-1x",
           C_GREY, -1, 1);
  snprintf(buf, sizeof(buf), "up %02lu:%02lu:%02lu",
           (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
           (unsigned long)(s % 60));
  gfx_text(SCR_W - 10 - gfx_text_w(buf, 1), 6, buf, C_SKY, -1, 1);
}

static void draw_foot(FAR const char *hint)
{
  gfx_fill(0, FOOT_Y, SCR_W, SCR_H - FOOT_Y, C_DKGREY);
  gfx_text(10, FOOT_Y + 7, hint, C_GREY, -1, 1);
  gfx_text(SCR_W - 10 - gfx_text_w("powered by baochip", 1), FOOT_Y + 7,
           "powered by baochip", C_BAO_O, -1, 1);
}

static void icon_xy(int i, FAR int *x, FAR int *y)
{
  *x = GRID_X + (i % GRID_COLS) * CELL_W;
  *y = GRID_Y + (i / GRID_COLS) * CELL_H;
}

static void draw_icon(int i)
{
  FAR struct icon_s *ic = &g_icons[i];
  int x;
  int y;
  bool sel = i == g_sel;

  icon_xy(i, &x, &y);
  draw_wallpaper(x, y, CELL_W, CELL_H);
  if (sel)
    {
      gfx_fill(x + 8, y + 4, CELL_W - 16, CELL_H - 10, C_DKBLUE);
      gfx_box(x + 8, y + 4, CELL_W - 16, CELL_H - 10, C_LTBLUE);
      gfx_box(x + 9, y + 5, CELL_W - 18, CELL_H - 12, C_LTBLUE);
    }

  switch (ic->kind)
    {
      case I_TERM:
        gfx_sprite(x + 28, y + 12, g_art_term, g_pal_term, 4);
        break;

      case I_FILES:
        gfx_sprite(x + 28, y + 12, g_art_files, g_pal_files, 4);
        break;

      case I_ABOUT:
        gfx_sprite(x + 28, y + 12, g_art_about, g_pal_about, 4);
        break;

      case I_LUA:
        if (strcmp(ic->name, "Snake") == 0)
          {
            gfx_sprite(x + 28, y + 12, g_art_snake, g_pal_snake, 4);
          }
        else if (strcmp(ic->name, "Breakout") == 0)
          {
            gfx_sprite(x + 28, y + 12, g_art_breakout, g_pal_breakout, 4);
          }
        else if (strcmp(ic->name, "Paint") == 0)
          {
            gfx_sprite(x + 28, y + 12, g_art_paint, g_pal_paint, 4);
          }
        else if (strcmp(ic->name, "Stars") == 0)
          {
            gfx_sprite(x + 28, y + 12, g_art_stars, g_pal_stars, 4);
          }
        else
          {
            gfx_sprite(x + 28, y + 12, g_art_script, g_pal_script, 4);
          }
        break;

      case I_DOOM:
        gfx_sprite(x + 28, y + 12, g_art_doom, g_pal_doom, 4);
        break;

      case I_REPL:
        gfx_sprite(x + 28, y + 12, g_art_lua, g_pal_lua, 4);
        break;

      default:
        gfx_sprite(x + 28, y + 12, g_art_script, g_pal_script, 4);
        break;
    }

  gfx_text_c(x + CELL_W / 2, y + 86, ic->name,
             sel ? C_WHITE : C_SKY, -1, 1);
}

static void draw_desktop(void)
{
  int i;

  gfx_begin();
  draw_bar();
  draw_wallpaper(0, BAR_H, SCR_W, FOOT_Y - BAR_H);
  for (i = 0; i < g_nicons; i++)
    {
      draw_icon(i);
    }

  draw_foot("");
  gfx_end();
}

static void draw_window(FAR const char *title)
{
  gfx_fill(WIN_X + 4, WIN_Y + 4, WIN_W, WIN_H, C_BLACK);
  gfx_fill(WIN_X, WIN_Y, WIN_W, WIN_H, C_BLACK);
  gfx_box(WIN_X - 1, WIN_Y - 1, WIN_W + 2, WIN_H + 2, C_GREY);
  gfx_fill(WIN_X, WIN_Y, WIN_W, TITLE_H, C_BLUE);
  gfx_text(WIN_X + 8, WIN_Y + 2, title, C_WHITE, -1, 1);
  gfx_fill(WIN_X + WIN_W - 20, WIN_Y + 3, 15, 14, C_RED);
  gfx_text(WIN_X + WIN_W - 16, WIN_Y + 2, "x", C_WHITE, -1, 1);
}

static bool in_close_box(int x, int y)
{
  return x >= WIN_X + WIN_W - 22 && x < WIN_X + WIN_W && y >= WIN_Y &&
         y < WIN_Y + TITLE_H;
}

/****************************************************************************
 * Icons
 ****************************************************************************/

static void add_icon(int kind, FAR const char *name, int builtin,
                     FAR const char *path)
{
  FAR struct icon_s *ic;

  if (g_nicons >= MAX_ICONS)
    {
      return;
    }

  ic = &g_icons[g_nicons++];
  ic->kind = kind;
  snprintf(ic->name, sizeof(ic->name), "%s", name);
  ic->builtin = builtin;
  snprintf(ic->path, sizeof(ic->path), "%s", path ? path : "");
}

static bool newest_drive(FAR char *dev, size_t len)
{
  struct stat st;
  char c;

  for (c = 'z'; c >= 'a'; c--)
    {
      snprintf(dev, len, "/dev/sd%c", c);
      if (stat(dev, &st) == 0)
        {
          return true;
        }
    }

  return false;
}

static void drive_check(void)
{
  static char mounted[16];
  char dev[16];
  bool any = newest_drive(dev, sizeof(dev));

  if (g_mounted)
    {
      if (any && strcmp(dev, mounted) == 0)
        {
          return;
        }

      umount(MOUNTPT);
      g_mounted = false;
      mounted[0] = 0;
    }

  if (any && (mount(dev, MOUNTPT, "vfat", 0, NULL) == 0 || errno == EBUSY))
    {
      g_mounted = true;
      snprintf(mounted, sizeof(mounted), "%s", dev);
    }
}

struct saved_s
{
  char magic[4];
  uint32_t len;
  char name[24];
};

int rram_write(uint32_t addr, FAR const uint8_t *data, uint32_t len);

static FAR const struct saved_s *saved_slot(int slot)
{
  FAR const struct saved_s *h =
    (FAR const struct saved_s *)(APPSTORE + slot * APPSLOT);

  if (memcmp(h->magic, "RNXL", 4) != 0 || h->len == 0 ||
      h->len > APPMAX || memchr(h->name, 0, sizeof(h->name)) == NULL)
    {
      return NULL;
    }

  return h;
}

static int saved_find(FAR const char *name)
{
  int i;

  for (i = 0; i < APPSLOTS; i++)
    {
      FAR const struct saved_s *h = saved_slot(i);

      if (h != NULL && strcasecmp(h->name, name) == 0)
        {
          return i;
        }
    }

  return -1;
}

static void build_icons(void)
{
  int i;

  g_nicons = 0;
  add_icon(I_TERM, "Terminal", -1, NULL);
  add_icon(I_FILES, "Files", -1, NULL);
  add_icon(I_REPL, "Lua", -1, NULL);
  for (i = 0; i < g_desk_nbuiltins; i++)
    {
      add_icon(I_LUA, g_desk_builtins[i].name, i, NULL);
    }

#ifdef CONFIG_GAMES_BAODOOM
  add_icon(I_DOOM, "Doom", -1, NULL);
#endif
  add_icon(I_ABOUT, "About", -1, NULL);

  for (i = 0; i < APPSLOTS; i++)
    {
      FAR const struct saved_s *h = saved_slot(i);

      if (h != NULL)
        {
          add_icon(I_SAVED, h->name, i, NULL);
        }
    }
}

/****************************************************************************
 * Messages
 ****************************************************************************/

static void message(FAR const char *title, FAR const char *text)
{
  int key;
  int x;
  int y;

  gfx_begin();
  gfx_fill(120, 170, 400, 120, C_BLACK);
  gfx_box(119, 169, 402, 122, C_GREY);
  gfx_fill(120, 170, 400, 20, C_DKRED);
  gfx_text(128, 172, title, C_WHITE, -1, 1);
  gfx_text(132, 206, text, C_WHITE, -1, 1);
  gfx_text(132, 262, "Press a key or click", C_GREY, -1, 1);
  gfx_end();

  flush_input();
  for (; ; )
    {
      key = desk_key();
      if (key >= 0 || desk_click(&x, &y))
        {
          break;
        }

      usleep(30000);
    }
}

static bool ask(FAR const char *title, FAR const char *text)
{
  int key;

  gfx_begin();
  gfx_fill(120, 170, 400, 120, C_BLACK);
  gfx_box(119, 169, 402, 122, C_GREY);
  gfx_fill(120, 170, 400, 20, C_BLUE);
  gfx_text(128, 172, title, C_WHITE, -1, 1);
  gfx_text(132, 206, text, C_WHITE, -1, 1);
  gfx_text(132, 262, "Enter yes, Esc no", C_GREY, -1, 1);
  gfx_end();

  flush_input();
  do
    {
      usleep(30000);
      key = desk_key();
    }
  while (key != KEY_ENTER && key != KEY_ESC);

  return key == KEY_ENTER;
}

/****************************************************************************
 * Apps on the desktop
 ****************************************************************************/

static uint8_t g_appbuf[APPSLOT];

static void save_to_desktop(FAR const char *path, FAR const char *file)
{
  FAR struct saved_s *h = (FAR struct saved_s *)g_appbuf;
  char name[24];
  char line[64];
  struct stat st;
  uint32_t addr;
  int slot;
  int fd;
  int n;
  int i;

  n = strlen(file) - 4;
  snprintf(name, sizeof(name), "%.*s", n > 15 ? 15 : n, file);

  if (stat(path, &st) != 0 || st.st_size == 0 || st.st_size > APPMAX)
    {
      message("Desktop", "That app is too big, 16 KB at most.");
      return;
    }

  slot = saved_find(name);
  if (slot < 0)
    {
      for (i = 0; i < APPSLOTS && slot < 0; i++)
        {
          if (saved_slot(i) == NULL)
            {
              slot = i;
            }
        }
    }

  if (slot < 0)
    {
      message("Desktop", "The desktop is full. Remove an app first.");
      return;
    }

  snprintf(line, sizeof(line), "Put %s on the desktop?", name);
  if (!ask("Desktop", line))
    {
      return;
    }

  fd = open(path, O_RDONLY);
  if (fd < 0)
    {
      message("Desktop", "Could not read the file.");
      return;
    }

  memset(g_appbuf, 0, sizeof(g_appbuf));
  n = read(fd, g_appbuf + 32, st.st_size);
  close(fd);
  if (n != st.st_size)
    {
      message("Desktop", "Could not read the file.");
      return;
    }

  addr = APPSTORE + slot * APPSLOT;
  memset(g_appbuf, 0xff, 32);
  if (rram_write(addr, g_appbuf, 32) != 0 ||
      rram_write(addr + 32, g_appbuf + 32, (n + 31) & ~31) != 0)
    {
      message("Desktop", "The RRAM write failed.");
      return;
    }

  memset(g_appbuf, 0, 32);
  memcpy(h->magic, "RNXL", 4);
  h->len = n;
  snprintf(h->name, sizeof(h->name), "%s", name);
  if (rram_write(addr, g_appbuf, 32) != 0 || saved_slot(slot) == NULL)
    {
      message("Desktop", "The RRAM write failed.");
      return;
    }

  snprintf(line, sizeof(line), "%s is on the desktop now.", name);
  message("Desktop", line);
}

static void remove_saved(int slot)
{
  FAR const struct saved_s *h = saved_slot(slot);
  uint8_t blank[32];
  char line[64];

  if (h == NULL)
    {
      return;
    }

  snprintf(line, sizeof(line), "Remove %s from the desktop?", h->name);
  if (!ask("Desktop", line))
    {
      return;
    }

  memset(blank, 0, sizeof(blank));
  if (rram_write(APPSTORE + slot * APPSLOT, blank, sizeof(blank)) != 0)
    {
      message("Desktop", "The RRAM write failed.");
    }
}

static int popup(int x, int y, FAR const char *const *items, int n)
{
  int w = 180;
  int h = n * 22 + 4;
  int i;
  int cx;
  int cy;
  int key;

  if (x + w > SCR_W - 4)
    {
      x = SCR_W - 4 - w;
    }

  if (y + h > SCR_H - 4)
    {
      y = SCR_H - 4 - h;
    }

  gfx_begin();
  gfx_fill(x, y, w, h, C_BLACK);
  gfx_box(x - 1, y - 1, w + 2, h + 2, C_GREY);
  for (i = 0; i < n; i++)
    {
      gfx_text(x + 10, y + 5 + i * 22, items[i], C_WHITE, -1, 1);
    }

  gfx_end();

  flush_input();
  g_rclick = false;
  for (; ; )
    {
      key = desk_key();
      if (key == KEY_ESC || key == KEY_F1 || desk_rclick(&cx, &cy))
        {
          return -1;
        }

      if (desk_click(&cx, &cy))
        {
          if (cx >= x && cx < x + w && cy >= y + 2 && cy < y + 2 + n * 22)
            {
              return (cy - y - 2) / 22;
            }

          return -1;
        }

      usleep(30000);
    }
}

static void remove_drive_app(FAR const char *path, FAR const char *name)
{
  char line[64];

  snprintf(line, sizeof(line), "Delete %s.lua from the USB drive?", name);
  if (!ask("USB drive", line))
    {
      return;
    }

  if (unlink(path) != 0)
    {
      message("USB drive", "Could not delete the file.");
    }
}

/****************************************************************************
 * Terminal
 ****************************************************************************/

static void run_terminal(bool lua)
{
  int x;
  int y;

  g_mode = M_TERM;
  gfx_begin();
  draw_window(lua ? "Lua    (os.exit() goes back to the shell, F1 closes)" :
                    "Terminal    (NuttX shell, F1 or x to close)");
  gfx_end();
  bao1x_term_place(TERM_X, TERM_Y, TERM_COLS, TERM_ROWS, true);
  flush_input();
  if (lua)
    {
      bao1x_term_input("lua\n", 4);
    }

  for (; ; )
    {
      int key = desk_key();

      if (key == KEY_F1)
        {
          break;
        }

      if (desk_click(&x, &y) && in_close_box(x, y))
        {
          break;
        }

      usleep(30000);
    }

  bao1x_term_place(TERM_X, TERM_Y, TERM_COLS, TERM_ROWS, false);
}

/****************************************************************************
 * Files and the text viewer
 ****************************************************************************/

static int entry_cmp(FAR const void *a, FAR const void *b)
{
  FAR const struct entry_s *x = a;
  FAR const struct entry_s *y = b;

  if (x->dir != y->dir)
    {
      return x->dir ? -1 : 1;
    }

  return strcasecmp(x->name, y->name);
}

static void read_dir(void)
{
  FAR DIR *d;
  FAR struct dirent *de;

  g_nfiles = 0;
  g_fsel = 0;
  g_ftop = 0;
  g_msg[0] = 0;

  if (strcmp(g_cwd, MOUNTPT) != 0)
    {
      snprintf(g_files[0].name, sizeof(g_files[0].name), "..");
      g_files[0].dir = true;
      g_files[0].size = 0;
      g_nfiles = 1;
    }

  d = opendir(g_cwd);
  if (d == NULL)
    {
      snprintf(g_msg, sizeof(g_msg), "Plug in a FAT formatted USB drive.");
      return;
    }

  while ((de = readdir(d)) != NULL && g_nfiles < MAX_FILES)
    {
      FAR struct entry_s *e = &g_files[g_nfiles];
      char path[200];
      struct stat st;

      if (de->d_name[0] == '.')
        {
          continue;
        }

      snprintf(e->name, sizeof(e->name), "%s", de->d_name);
      snprintf(path, sizeof(path), "%s/%s", g_cwd, de->d_name);
      e->dir = de->d_type == DT_DIR;
      e->size = stat(path, &st) == 0 ? (uint32_t)st.st_size : 0;
      g_nfiles++;
    }

  closedir(d);
  qsort(g_nfiles > 0 && g_files[0].name[0] == '.' ? &g_files[1] : g_files,
        g_nfiles > 0 && g_files[0].name[0] == '.' ? g_nfiles - 1 : g_nfiles,
        sizeof(struct entry_s), entry_cmp);
  if (g_nfiles == 0)
    {
      snprintf(g_msg, sizeof(g_msg), "This folder is empty.");
    }
}

static void draw_files(void)
{
  char title[160];
  int i;

  snprintf(title, sizeof(title), "Files    %s", g_cwd);
  gfx_begin();
  draw_window(title);
  gfx_text(WIN_X + 12, WIN_Y + 26, "Name", C_SKY, -1, 1);
  gfx_text(WIN_X + 440, WIN_Y + 26, "Size", C_SKY, -1, 1);
  gfx_fill(WIN_X + 8, WIN_Y + 44, WIN_W - 16, 1, C_DKGREY);

  for (i = 0; i < LIST_ROWS && g_ftop + i < g_nfiles; i++)
    {
      FAR struct entry_s *e = &g_files[g_ftop + i];
      int y = WIN_Y + 48 + i * 18;
      bool sel = g_ftop + i == g_fsel;
      char size[16];

      if (sel)
        {
          gfx_fill(WIN_X + 8, y, WIN_W - 16, 18, C_DKBLUE);
        }

      gfx_fill(WIN_X + 14, y + 4, 10, 9, e->dir ? C_ORANGE : C_GREY);
      gfx_text(WIN_X + 32, y + 1, e->name, sel ? C_WHITE : C_GREY, -1, 1);
      if (!e->dir)
        {
          if (e->size >= 1024)
            {
              snprintf(size, sizeof(size), "%lu KB",
                       (unsigned long)((e->size + 1023) / 1024));
            }
          else
            {
              snprintf(size, sizeof(size), "%lu B", (unsigned long)e->size);
            }

          gfx_text(WIN_X + 440, y + 1, size, C_GREY, -1, 1);
        }
    }

  if (g_msg[0])
    {
      gfx_text(WIN_X + 32, WIN_Y + 60, g_msg, C_YELLOW, -1, 1);
    }

  gfx_text(WIN_X + 8, WIN_Y + WIN_H - 18,
           "Enter opens   Backspace goes up   D puts a .lua on the desktop",
           C_DKGREY, -1, 1);
  gfx_end();
}

static void draw_view(void)
{
  char title[80];
  int line = 0;
  int row = 0;
  int i = 0;

  snprintf(title, sizeof(title), "%s    (arrows scroll, Esc back)", g_vname);
  gfx_begin();
  draw_window(title);

  while (i < g_viewlen && row < VIEW_ROWS)
    {
      char buf[VIEW_COLS + 1];
      int n = 0;

      while (i < g_viewlen && g_view[i] != '\n' && n < VIEW_COLS)
        {
          char c = g_view[i++];

          if (c == '\t')
            {
              c = ' ';
            }

          if (c != '\r')
            {
              buf[n++] = c;
            }
        }

      if (i < g_viewlen && g_view[i] == '\n')
        {
          i++;
        }

      buf[n] = 0;
      if (line >= g_vtop)
        {
          gfx_text(WIN_X + 8, WIN_Y + 26 + row * 16, buf, C_WHITE, -1, 1);
          row++;
        }

      line++;
    }

  gfx_end();
}

static void view_file(FAR const char *path, FAR const char *name)
{
  int fd = open(path, O_RDONLY);
  int key;

  if (fd < 0)
    {
      message("Files", "That file could not be opened.");
      return;
    }

  g_view = malloc(VIEW_MAX);
  if (g_view == NULL)
    {
      close(fd);
      message("Files", "Not enough memory for that file.");
      return;
    }

  g_viewlen = read(fd, g_view, VIEW_MAX);
  close(fd);
  if (g_viewlen < 0)
    {
      g_viewlen = 0;
    }

  snprintf(g_vname, sizeof(g_vname), "%s", name);
  g_vtop = 0;
  g_mode = M_VIEW;
  draw_view();

  for (; ; )
    {
      int x;
      int y;
      int top = g_vtop;

      key = desk_key();
      if (key == KEY_ESC || key == KEY_F1 || key == KEY_BS ||
          (desk_click(&x, &y) && in_close_box(x, y)))
        {
          break;
        }

      if (key == KEY_DOWN || key == ' ')
        {
          g_vtop += key == ' ' ? VIEW_ROWS : 1;
        }
      else if (key == KEY_UP && g_vtop > 0)
        {
          g_vtop--;
        }
      else if (key == KEY_PGDN)
        {
          g_vtop += VIEW_ROWS;
        }
      else if (key == KEY_PGUP)
        {
          g_vtop = g_vtop > VIEW_ROWS ? g_vtop - VIEW_ROWS : 0;
        }
      else if (key == KEY_HOME)
        {
          g_vtop = 0;
        }

      if (top != g_vtop)
        {
          draw_view();
        }

      usleep(30000);
    }

  free(g_view);
  g_view = NULL;
  g_mode = M_FILES;
}

static void run_app_path(FAR const char *path);

static void files_open(int i)
{
  FAR struct entry_s *e = &g_files[i];
  char path[200];
  int n;

  if (e->dir)
    {
      if (strcmp(e->name, "..") == 0)
        {
          FAR char *slash = strrchr(g_cwd, '/');

          if (slash != NULL && slash != g_cwd)
            {
              *slash = 0;
            }
        }
      else if (strlen(g_cwd) + strlen(e->name) + 2 < sizeof(g_cwd))
        {
          strcat(g_cwd, "/");
          strcat(g_cwd, e->name);
        }

      read_dir();
      return;
    }

  snprintf(path, sizeof(path), "%s/%s", g_cwd, e->name);
  n = strlen(e->name);
  if (n > 4 && strcasecmp(e->name + n - 4, ".lua") == 0)
    {
      run_app_path(path);
      g_mode = M_FILES;
    }
  else
    {
      view_file(path, e->name);
    }
}

static void run_files(void)
{
  g_mode = M_FILES;
  drive_check();
  snprintf(g_cwd, sizeof(g_cwd), MOUNTPT);
  read_dir();
  draw_files();
  flush_input();

  for (; ; )
    {
      int key = desk_key();
      int old = g_fsel;
      int x;
      int y;
      bool redraw = false;

      if (key == KEY_F1 || key == KEY_ESC)
        {
          break;
        }

      if (desk_rclick(&x, &y) &&
          y >= WIN_Y + 48 && y < WIN_Y + 48 + LIST_ROWS * 18)
        {
          int i = g_ftop + (y - WIN_Y - 48) / 18;

          if (i < g_nfiles)
            {
              FAR struct entry_s *e = &g_files[i];
              int n = strlen(e->name);
              int c;

              g_fsel = i;
              draw_files();
              if (!e->dir && n > 4 &&
                  strcasecmp(e->name + n - 4, ".lua") == 0)
                {
                  static const char *const m_lua[] =
                  {
                    "Open", "Copy to desktop"
                  };

                  c = popup(x, y, m_lua, 2);
                }
              else
                {
                  static const char *const m_open[] =
                  {
                    "Open"
                  };

                  c = popup(x, y, m_open, 1);
                }

              if (c == 0)
                {
                  files_open(i);
                }
              else if (c == 1)
                {
                  char path[200];

                  snprintf(path, sizeof(path), "%s/%s", g_cwd, e->name);
                  save_to_desktop(path, e->name);
                }

              draw_files();
            }
        }

      if (desk_click(&x, &y))
        {
          if (in_close_box(x, y))
            {
              break;
            }

          if (y >= WIN_Y + 48 && y < WIN_Y + 48 + LIST_ROWS * 18)
            {
              int i = g_ftop + (y - WIN_Y - 48) / 18;

              if (i < g_nfiles)
                {
                  if (i == g_fsel)
                    {
                      files_open(i);
                    }

                  g_fsel = i;
                  redraw = true;
                }
            }
        }

      if (key == KEY_DOWN && g_fsel + 1 < g_nfiles)
        {
          g_fsel++;
        }
      else if (key == KEY_UP && g_fsel > 0)
        {
          g_fsel--;
        }
      else if (key == KEY_PGDN)
        {
          g_fsel = g_fsel + LIST_ROWS < g_nfiles ? g_fsel + LIST_ROWS :
                   g_nfiles - 1;
        }
      else if (key == KEY_PGUP)
        {
          g_fsel = g_fsel > LIST_ROWS ? g_fsel - LIST_ROWS : 0;
        }
      else if (key == KEY_ENTER && g_nfiles > 0)
        {
          files_open(g_fsel);
          redraw = true;
        }
      else if (key == KEY_BS && strcmp(g_cwd, MOUNTPT) != 0)
        {
          files_open(0);
          redraw = true;
        }
      else if ((key == 'd' || key == 'D') && g_nfiles > 0 &&
               !g_files[g_fsel].dir &&
               strlen(g_files[g_fsel].name) > 4 &&
               strcasecmp(g_files[g_fsel].name +
                          strlen(g_files[g_fsel].name) - 4, ".lua") == 0)
        {
          char path[200];

          snprintf(path, sizeof(path), "%s/%s", g_cwd,
                   g_files[g_fsel].name);
          save_to_desktop(path, g_files[g_fsel].name);
          redraw = true;
        }

      if (g_fsel < 0)
        {
          g_fsel = 0;
        }

      if (g_fsel < g_ftop)
        {
          g_ftop = g_fsel;
        }

      if (g_fsel >= g_ftop + LIST_ROWS)
        {
          g_ftop = g_fsel - LIST_ROWS + 1;
        }

      if (redraw || old != g_fsel)
        {
          draw_files();
        }

      usleep(30000);
    }
}

/****************************************************************************
 * About
 ****************************************************************************/

static void run_about(void)
{
  struct mallinfo mi = mallinfo();
  char line[96];
  uint32_t s = desk_ms() / 1000;
  int x;
  int y;

  g_mode = M_ABOUT;
  gfx_begin();
  draw_window("About");
  gfx_text(WIN_X + 32, WIN_Y + 44, "CPU:     Baochip-1x RV32IMAC", C_WHITE, -1,
           1);
  gfx_text(WIN_X + 32, WIN_Y + 68, "Speed:   350 MHz", C_WHITE, -1, 1);
  snprintf(line, sizeof(line), "Memory:  %lu KB free of %lu KB",
           (unsigned long)(mi.fordblks / 1024),
           (unsigned long)(mi.arena / 1024));
  gfx_text(WIN_X + 32, WIN_Y + 92, line, C_WHITE, -1, 1);
  snprintf(line, sizeof(line), "Up:      %02lu:%02lu:%02lu",
           (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
           (unsigned long)(s % 60));
  gfx_text(WIN_X + 32, WIN_Y + 116, line, C_WHITE, -1, 1);
  gfx_text(WIN_X + 32, WIN_Y + 160, "By Armstrong Subero", C_SKY, -1, 1);

  gfx_text(WIN_X + 32, WIN_Y + 238, "powered by", C_GREY, -1, 1);
  bao_logo(WIN_X + 38, WIN_Y + 258, 40, 10, true);
  gfx_text(WIN_X + 160, WIN_Y + 300, "The Baochip logo is shown to credit",
           C_DKGREY, -1, 1);
  gfx_text(WIN_X + 160, WIN_Y + 318, "the chip this runs on. This is not a",
           C_DKGREY, -1, 1);
  gfx_text(WIN_X + 160, WIN_Y + 336, "Baochip product.", C_DKGREY, -1, 1);
  gfx_end();

  flush_input();
  for (; ; )
    {
      int key = desk_key();

      if (key == KEY_F1 || key == KEY_ESC || key == KEY_ENTER ||
          (desk_click(&x, &y) && in_close_box(x, y)))
        {
          break;
        }

      usleep(30000);
    }
}

/****************************************************************************
 * Lua apps
 ****************************************************************************/

static void app_done(int ret, FAR const char *err)
{
  bao1x_scr_arrow(true);
  flush_input();
  if (ret != 0 && err[0])
    {
      char line[52];

      snprintf(line, sizeof(line), "%.48s", err);
      message("The app stopped with an error", line);
    }
}

static void run_app_path(FAR const char *path)
{
  char err[128];
  int ret;

  g_mode = M_APP;
  flush_input();
  desk_quit_clear();
  ret = desk_run_lua_file(path, err, sizeof(err));
  app_done(ret, err);
}

static void run_saved(int slot)
{
  FAR const struct saved_s *h = saved_slot(slot);
  char err[128];
  int ret;

  if (h == NULL)
    {
      return;
    }

  g_mode = M_APP;
  flush_input();
  desk_quit_clear();
  ret = desk_run_lua_buffer(h->name, (FAR const char *)(h + 1), h->len,
                            err, sizeof(err));
  app_done(ret, err);
}

static void run_builtin(int i)
{
  char err[128];
  int ret;

  g_mode = M_APP;
  flush_input();
  desk_quit_clear();
  ret = desk_run_lua_string(g_desk_builtins[i].name, g_desk_builtins[i].src,
                            err, sizeof(err));
  app_done(ret, err);
}

/****************************************************************************
 * Doom
 ****************************************************************************/

#ifdef CONFIG_GAMES_BAODOOM

#define WHX_RRAM        0x60160000u
#define WHX_MAX         (APPSTORE - WHX_RRAM)
#define WHX_CHUNK       4096

int doom_main(int argc, FAR char *argv[]);

static uint8_t g_chunk[WHX_CHUNK];

static bool doom_installed(void)
{
  return memcmp((FAR const void *)WHX_RRAM, "IWHX", 4) == 0;
}

static void install_progress(uint32_t done, uint32_t total)
{
  char line[64];

  snprintf(line, sizeof(line), "%lu of %lu KB",
           (unsigned long)(done / 1024), (unsigned long)(total / 1024));
  gfx_begin();
  gfx_fill(140, 260, 360, 14, C_DKGREY);
  gfx_fill(140, 260, (int)((uint64_t)360 * done / total), 14, C_LTBLUE);
  gfx_fill(140, 282, 360, 16, C_BLACK);
  gfx_text_c(320, 282, line, C_WHITE, -1, 1);
  gfx_end();
}

static int doom_install(void)
{
  static const char *const names[] =
  {
    MOUNTPT "/doom1.whx", MOUNTPT "/DOOM1.WHX"
  };

  uint8_t first[32];
  struct stat st;
  uint32_t off;
  int fd = -1;
  int key;
  size_t i;
  char line[64];

  drive_check();
  for (i = 0; i < sizeof(names) / sizeof(names[0]) && fd < 0; i++)
    {
      fd = open(names[i], O_RDONLY);
    }

  if (fd < 0)
    {
      message("Doom", "Put doom1.whx on the USB drive first.");
      return -1;
    }

  if (fstat(fd, &st) != 0 || st.st_size < 64 || st.st_size > WHX_MAX ||
      read(fd, first, sizeof(first)) != sizeof(first) ||
      memcmp(first, "IWHX", 4) != 0)
    {
      close(fd);
      message("Doom", "doom1.whx on the drive is not a WHX file.");
      return -1;
    }

  gfx_begin();
  gfx_fill(100, 150, 440, 170, C_BLACK);
  gfx_box(99, 149, 442, 172, C_GREY);
  gfx_fill(100, 150, 440, 20, C_BLUE);
  gfx_text(108, 152, "Install Doom data", C_WHITE, -1, 1);
  snprintf(line, sizeof(line), "Copy doom1.whx (%lu KB) into RRAM",
           (unsigned long)(st.st_size / 1024));
  gfx_text(116, 184, line, C_WHITE, -1, 1);
  gfx_text(116, 202, "runtime storage at 0x60160000, once?", C_WHITE, -1, 1);
  gfx_text(116, 230, "Enter copies, Esc cancels", C_GREY, -1, 1);
  gfx_end();

  flush_input();
  do
    {
      usleep(30000);
      key = desk_key();
    }
  while (key != KEY_ENTER && key != KEY_ESC);

  if (key == KEY_ESC)
    {
      close(fd);
      return -1;
    }

  gfx_begin();
  gfx_fill(100, 222, 440, 96, C_BLACK);
  gfx_text(116, 230, "Copying, keep the drive plugged in", C_YELLOW, -1, 1);
  gfx_end();

  memset(g_chunk, 0xff, 32);
  if (rram_write(WHX_RRAM, g_chunk, 32) != 0)
    {
      close(fd);
      message("Doom", "The RRAM write failed.");
      return -1;
    }

  for (off = 32; off < (uint32_t)st.st_size; )
    {
      ssize_t n = read(fd, g_chunk, WHX_CHUNK);

      if (n <= 0 || rram_write(WHX_RRAM + off, g_chunk, (uint32_t)n) != 0)
        {
          close(fd);
          message("Doom", "The copy failed. Open Doom to try again.");
          return -1;
        }

      off += n;
      if ((off & 0xffff) < WHX_CHUNK || off >= (uint32_t)st.st_size)
        {
          install_progress(off, st.st_size);
        }
    }

  close(fd);
  if (rram_write(WHX_RRAM, first, sizeof(first)) != 0 || !doom_installed())
    {
      message("Doom", "The last RRAM write failed.");
      return -1;
    }

  return 0;
}

static void run_doom(void)
{
  static bool ran;
  int status;
  pid_t pid;

  if (ran)
    {
      message("Doom", "Doom runs once a boot. Reset to play again.");
      return;
    }

  if (!doom_installed() && doom_install() != 0)
    {
      return;
    }

  g_mode = M_APP;
  flush_input();
  ran = true;
  pid = task_create("doom", CONFIG_GAMES_BAODOOM_PRIORITY,
                    CONFIG_GAMES_BAODOOM_STACKSIZE, doom_main, NULL);
  if (pid < 0)
    {
      message("Doom", "Doom did not start.");
      return;
    }

  waitpid(pid, &status, 0);
  app_done(0, "");
}

#endif

static void open_icon(int i)
{
  FAR struct icon_s *ic = &g_icons[i];

  switch (ic->kind)
    {
      case I_TERM:
        run_terminal(false);
        break;

      case I_REPL:
        run_terminal(true);
        break;

      case I_FILES:
        run_files();
        break;

      case I_ABOUT:
        run_about();
        break;

      case I_LUA:
        run_builtin(ic->builtin);
        break;

      case I_SAVED:
        run_saved(ic->builtin);
        break;

#ifdef CONFIG_GAMES_BAODOOM
      case I_DOOM:
        run_doom();
        break;
#endif

      default:
        run_app_path(ic->path);
        break;
    }

  g_mode = M_DESK;
  drive_check();
  build_icons();
  if (g_sel >= g_nicons)
    {
      g_sel = 0;
    }

  draw_desktop();
  flush_input();
}

static int icon_at(int x, int y)
{
  int i;

  for (i = 0; i < g_nicons; i++)
    {
      int ix;
      int iy;

      icon_xy(i, &ix, &iy);
      if (x >= ix + 8 && x < ix + CELL_W - 8 && y >= iy + 4 &&
          y < iy + CELL_H - 6)
        {
          return i;
        }
    }

  return -1;
}

static void select_icon(int i)
{
  int old = g_sel;

  if (i == old || i < 0 || i >= g_nicons)
    {
      return;
    }

  g_sel = i;
  gfx_begin();
  draw_icon(old);
  draw_icon(i);
  gfx_end();
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

int main(int argc, FAR char *argv[])
{
  static bool running;
  uint32_t last_bar = 0;
  uint32_t last_drive = 0;
  int last_mx = -1;
  int last_my = -1;

  if (running)
    {
      printf("The desktop is already running.\n");
      return 1;
    }

  running = true;
  while (bao1x_scr_fb() == NULL)
    {
      usleep(100000);
    }

  bao1x_term_place(TERM_X, TERM_Y, TERM_COLS, TERM_ROWS, false);
  bao1x_input_hooks(key_hook, mouse_hook);
  bao1x_scr_arrow(false);

  boot_animation();

  g_mode = M_DESK;
  drive_check();
  build_icons();
  bao1x_scr_arrow(true);
  draw_desktop();
  flush_input();
  last_mx = g_mx;
  last_my = g_my;

  for (; ; )
    {
      uint32_t now = desk_ms();
      int key = desk_key();
      int x;
      int y;

      if (now - last_bar >= 1000)
        {
          last_bar = now;
          gfx_begin();
          draw_bar();
          gfx_end();
        }

      if (now - last_drive >= 1500)
        {
          bool was = g_mounted;

          last_drive = now;
          drive_check();
          if (was != g_mounted)
            {
              build_icons();
              if (g_sel >= g_nicons)
                {
                  g_sel = 0;
                }

              draw_desktop();
            }
        }

      if (g_mx != last_mx || g_my != last_my)
        {
          int i;

          last_mx = g_mx;
          last_my = g_my;
          i = icon_at(last_mx, last_my);
          if (i >= 0)
            {
              select_icon(i);
            }
        }

      if (desk_rclick(&x, &y))
        {
          int i = icon_at(x, y);

          if (i >= 0)
            {
              static const char *const m_drive[] =
              {
                "Open", "Copy to desktop", "Delete from drive"
              };

              static const char *const m_saved[] =
              {
                "Open", "Delete from desktop"
              };

              static const char *const m_plain[] =
              {
                "Open"
              };

              FAR struct icon_s *ic = &g_icons[i];
              int c;

              select_icon(i);
              if (ic->kind == I_SCRIPT)
                {
                  c = popup(x, y, m_drive, 3);
                }
              else if (ic->kind == I_SAVED)
                {
                  c = popup(x, y, m_saved, 2);
                }
              else
                {
                  c = popup(x, y, m_plain, 1);
                }

              if (c == 0)
                {
                  open_icon(i);
                }
              else if (c == 1 && ic->kind == I_SCRIPT)
                {
                  FAR const char *f = strrchr(ic->path, '/');

                  save_to_desktop(ic->path, f != NULL ? f + 1 : ic->path);
                }
              else if (c == 1 && ic->kind == I_SAVED)
                {
                  remove_saved(ic->builtin);
                }
              else if (c == 2)
                {
                  remove_drive_app(ic->path, ic->name);
                }

              if (c != 0)
                {
                  build_icons();
                  if (g_sel >= g_nicons)
                    {
                      g_sel = 0;
                    }

                  draw_desktop();
                  flush_input();
                }

              last_mx = g_mx;
              last_my = g_my;
              continue;
            }
        }

      if (desk_click(&x, &y))
        {
          int i = icon_at(x, y);

          if (i >= 0)
            {
              select_icon(i);
              open_icon(i);
              last_mx = g_mx;
              last_my = g_my;
              continue;
            }
        }

      switch (key)
        {
          case KEY_RIGHT:
            select_icon(g_sel + 1 < g_nicons ? g_sel + 1 : g_sel);
            break;

          case KEY_LEFT:
            select_icon(g_sel > 0 ? g_sel - 1 : 0);
            break;

          case KEY_DOWN:
            select_icon(g_sel + GRID_COLS < g_nicons ? g_sel + GRID_COLS :
                        g_sel);
            break;

          case KEY_UP:
            select_icon(g_sel >= GRID_COLS ? g_sel - GRID_COLS : g_sel);
            break;

          case KEY_ENTER:
          case ' ':
            open_icon(g_sel);
            last_mx = g_mx;
            last_my = g_my;
            break;

          case KEY_DEL:
          case KEY_BS:
            if (g_icons[g_sel].kind == I_SAVED ||
                g_icons[g_sel].kind == I_SCRIPT)
              {
                if (g_icons[g_sel].kind == I_SAVED)
                  {
                    remove_saved(g_icons[g_sel].builtin);
                  }
                else
                  {
                    remove_drive_app(g_icons[g_sel].path,
                                     g_icons[g_sel].name);
                  }

                build_icons();
                if (g_sel >= g_nicons)
                  {
                    g_sel = 0;
                  }

                draw_desktop();
                flush_input();
              }
            break;

          case 't':
            open_icon(0);
            last_mx = g_mx;
            last_my = g_my;
            break;

          default:
            break;
        }

      usleep(30000);
    }

  return 0;
}
