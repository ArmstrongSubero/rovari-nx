/****************************************************************************
 * apps/games/baodoom/port/i_timer.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Doom's timer on NuttX's monotonic clock.
 *
 ****************************************************************************/

#include "doomport.h"
#include "i_timer.h"
#include "doomtype.h"

int I_GetTime(void)
{
  return (int)(time_us_64() * TICRATE / 1000000u);
}

int I_GetTimeMS(void)
{
  return (int)(time_us_64() / 1000u);
}

void I_Sleep(int ms)
{
  sleep_ms(ms);
}

void I_WaitVBL(int count)
{
  I_Sleep((count * 1000) / 70);
}

void I_InitTimer(void)
{
}
