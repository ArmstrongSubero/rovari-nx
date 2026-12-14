/****************************************************************************
 * apps/games/baodoom/port/shim/SDL_filesystem.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Doom's config code asks SDL where to keep its files; here, nowhere.
 *
 ****************************************************************************/

#ifndef __BAODOOM_SDL_FILESYSTEM_H
#define __BAODOOM_SDL_FILESYSTEM_H

#include <stddef.h>

static inline char *SDL_GetPrefPath(const char *org, const char *app)
{
  (void)org;
  (void)app;

  return NULL;
}

#define SDL_free(p)         ((void)(p))

#endif
