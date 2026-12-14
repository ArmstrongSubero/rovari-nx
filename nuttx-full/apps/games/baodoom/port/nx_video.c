/****************************************************************************
 * apps/games/baodoom/port/nx_video.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Doom's 320x200 frame onto the Dabao's 640x480 VGA frame. A Doom pixel
 * becomes a 2x2 block, and the four pixels of the block are an ordered
 * dither between the two nearest of the 64 VGA colours, which gives about
 * seven levels a channel in place of four.
 *
 ****************************************************************************/

#include "nx_video.h"

#define VGA_W           640
#define DOOM_W          320
#define TOP             40

FAR uint8_t *bao1x_scr_fb(void);
void bao1x_scr_lock(void);
void bao1x_scr_unlock(void);

static uint8_t g_dither[256][4];        /* top left, top right, bottom left, bottom right */
static FAR uint8_t *g_vga;

/* 2x2 Bayer thresholds, in quarters */

static const uint8_t g_bayer[4] = { 0, 2, 3, 1 };

static int channel(int v, int sub)
{
  int scaled = v * 3 * 4 / 255;         /* 0 to 12, quarter levels */
  int base = scaled / 4;
  int frac = scaled % 4;

  if (base >= 3)
    {
      return 3;
    }

  return base + (frac > g_bayer[sub] ? 1 : 0);
}

void nx_set_rgb(int index, int r, int g, int b)
{
  int sub;

  for (sub = 0; sub < 4; sub++)
    {
      g_dither[index & 0xff][sub] = (uint8_t)((channel(r, sub) << 4) |
                                              (channel(g, sub) << 2) |
                                              channel(b, sub));
    }
}

void nx_init_graphics(void)
{
  int i;

  for (i = 0; i < 256; i++)
    {
      nx_set_rgb(i, i, i, i);
    }

  g_vga = bao1x_scr_fb();
  if (g_vga != NULL)
    {
      bao1x_scr_lock();
      memset(g_vga, 0, VGA_W * 480);
      bao1x_scr_unlock();
    }
}

void nx_begin_frame(void)
{
  bao1x_scr_lock();
  g_vga = bao1x_scr_fb();
}

void nx_put_line(int y, const uint16_t *line)
{
  FAR uint8_t *top;
  FAR uint8_t *bot;
  int x;

  if (g_vga == NULL)
    {
      return;
    }

  top = g_vga + (TOP + 2 * y) * VGA_W;
  bot = top + VGA_W;
  for (x = 0; x < DOOM_W; x++)
    {
      const uint8_t *d = g_dither[line[x] & 0xff];

      top[2 * x] = d[0];
      top[2 * x + 1] = d[1];
      bot[2 * x] = d[2];
      bot[2 * x + 1] = d[3];
    }
}

void nx_end_frame(void)
{
  bao1x_scr_unlock();
}
