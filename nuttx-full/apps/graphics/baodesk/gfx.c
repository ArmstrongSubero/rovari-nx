/****************************************************************************
 * apps/graphics/baodesk/gfx.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * Drawing into the 640x480 frame, one byte a pixel.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <stdlib.h>
#include <string.h>

#include "desk.h"

FAR uint8_t *g_fb;

void gfx_begin(void)
{
  bao1x_scr_lock();
  g_fb = bao1x_scr_fb();
}

void gfx_end(void)
{
  bao1x_scr_unlock();
}

void gfx_pixel(int x, int y, uint8_t c)
{
  if (x >= 0 && y >= 0 && x < SCR_W && y < SCR_H)
    {
      g_fb[y * SCR_W + x] = c;
    }
}

void gfx_fill(int x, int y, int w, int h, uint8_t c)
{
  int i;

  if (x < 0)
    {
      w += x;
      x = 0;
    }

  if (y < 0)
    {
      h += y;
      y = 0;
    }

  if (x + w > SCR_W)
    {
      w = SCR_W - x;
    }

  if (y + h > SCR_H)
    {
      h = SCR_H - y;
    }

  if (w <= 0 || h <= 0)
    {
      return;
    }

  for (i = 0; i < h; i++)
    {
      memset(g_fb + (y + i) * SCR_W + x, c, w);
    }
}

void gfx_box(int x, int y, int w, int h, uint8_t c)
{
  gfx_fill(x, y, w, 1, c);
  gfx_fill(x, y + h - 1, w, 1, c);
  gfx_fill(x, y, 1, h, c);
  gfx_fill(x + w - 1, y, 1, h, c);
}

void gfx_line(int x0, int y0, int x1, int y1, uint8_t c)
{
  int dx = abs(x1 - x0);
  int dy = -abs(y1 - y0);
  int sx = x0 < x1 ? 1 : -1;
  int sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;

  for (; ; )
    {
      int e2;

      gfx_pixel(x0, y0, c);
      if (x0 == x1 && y0 == y1)
        {
          break;
        }

      e2 = 2 * err;
      if (e2 >= dy)
        {
          err += dy;
          x0 += sx;
        }

      if (e2 <= dx)
        {
          err += dx;
          y0 += sy;
        }
    }
}

void gfx_circle(int cx, int cy, int r, uint8_t c, bool filled)
{
  int y;

  if (!filled)
    {
      gfx_ring(cx, cy, r, r - 1, c);
      return;
    }

  for (y = -r; y <= r; y++)
    {
      int x = 0;

      while ((x + 1) * (x + 1) + y * y <= r * r)
        {
          x++;
        }

      gfx_fill(cx - x, cy + y, 2 * x + 1, 1, c);
    }
}

void gfx_ring(int cx, int cy, int r_out, int r_in, uint8_t c)
{
  int y;

  for (y = -r_out; y <= r_out; y++)
    {
      int xo = 0;
      int xi = -1;

      while ((xo + 1) * (xo + 1) + y * y <= r_out * r_out)
        {
          xo++;
        }

      if (y * y < r_in * r_in)
        {
          xi = 0;
          while ((xi + 1) * (xi + 1) + y * y < r_in * r_in)
            {
              xi++;
            }
        }

      if (xi < 0)
        {
          gfx_fill(cx - xo, cy + y, 2 * xo + 1, 1, c);
        }
      else
        {
          gfx_fill(cx - xo, cy + y, xo - xi, 1, c);
          gfx_fill(cx + xi + 1, cy + y, xo - xi, 1, c);
        }
    }
}

void gfx_text(int x, int y, FAR const char *s, uint8_t fg, int bg,
              int scale)
{
  bao1x_scr_text(x, y, s, fg, bg, scale);
}

int gfx_text_w(FAR const char *s, int scale)
{
  return (int)strlen(s) * 8 * scale;
}

void gfx_text_c(int cx, int y, FAR const char *s, uint8_t fg, int bg,
                int scale)
{
  gfx_text(cx - gfx_text_w(s, scale) / 2, y, s, fg, bg, scale);
}

/* A checkerboard of two colours, a third shade between them */

void gfx_dither(int x, int y, int w, int h, uint8_t a, uint8_t b)
{
  static uint8_t row[2][SCR_W + 1];
  static int ca = -1;
  static int cb = -1;
  int i;

  if (a != ca || b != cb)
    {
      for (i = 0; i <= SCR_W; i++)
        {
          row[0][i] = (i & 1) ? a : b;
          row[1][i] = (i & 1) ? b : a;
        }

      ca = a;
      cb = b;
    }

  if (x < 0)
    {
      w += x;
      x = 0;
    }

  if (x + w > SCR_W)
    {
      w = SCR_W - x;
    }

  if (w <= 0)
    {
      return;
    }

  for (i = 0; i < h; i++)
    {
      int yy = y + i;

      if (yy >= 0 && yy < SCR_H)
        {
          memcpy(g_fb + yy * SCR_W + x, &row[yy & 1][x], w);
        }
    }
}

/* Pixel art: one string a row, '.' clear, 'a' to 'z' an index into pal */

void gfx_sprite(int x, int y, FAR const char *const *rows,
                FAR const uint8_t *pal, int scale)
{
  int r;

  for (r = 0; rows[r] != NULL; r++)
    {
      FAR const char *p = rows[r];
      int c;

      for (c = 0; p[c]; c++)
        {
          if (p[c] >= 'a' && p[c] <= 'z')
            {
              gfx_fill(x + c * scale, y + r * scale, scale, scale,
                       pal[p[c] - 'a']);
            }
        }
    }
}
