/****************************************************************************
 * apps/games/baodoom/port/nx_video.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Doom's 320x200 frame onto the Dabao's 640x480 VGA frame.
 *
 ****************************************************************************/

#ifndef __BAODOOM_NX_VIDEO_H
#define __BAODOOM_NX_VIDEO_H

#include "doomport.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The VGA frame packs RRGGBB; the text mode table below uses it */

#define PICO_SCANVIDEO_PIXEL_FROM_RGB8(r, g, b) \
  ((uint16_t)((((r) >> 6) << 4) | (((g) >> 6) << 2) | ((b) >> 6)))

void nx_init_graphics(void);
void nx_set_rgb(int index, int r, int g, int b);
void nx_begin_frame(void);
void nx_put_line(int y, const uint16_t *line);
void nx_end_frame(void);
void I_NuttxPresent(void);

#ifdef __cplusplus
}
#endif

#endif
