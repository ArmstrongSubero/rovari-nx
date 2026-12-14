/****************************************************************************
 * apps/games/baodoom/port/shim/SDL_endian.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The byte order macros Doom takes from SDL. The Baochip is little endian.
 *
 ****************************************************************************/

#ifndef __BAODOOM_SDL_ENDIAN_H
#define __BAODOOM_SDL_ENDIAN_H

#define SDL_SwapLE16(x)     (x)
#define SDL_SwapLE32(x)     (x)
#define SDL_SwapBE16(x)     __builtin_bswap16(x)
#define SDL_SwapBE32(x)     __builtin_bswap32(x)
#define SDL_LITTLE_ENDIAN   1234
#define SDL_BIG_ENDIAN      4321
#define SDL_BYTEORDER       SDL_LITTLE_ENDIAN

#endif
