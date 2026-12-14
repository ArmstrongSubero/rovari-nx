/****************************************************************************
 * apps/games/baodoom/port/doom_main.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Starts RP2040 Doom on the Dabao's VGA screen, once its data is in RRAM
 * at DOOM_WHX_RRAM. The desktop runs it as a
 * task and waits for it; quitting from the game's menu ends the task.
 * Doom keeps its state in static data it never resets, so it runs once a
 * boot.
 *
 ****************************************************************************/

#include "doomport.h"

#include "i_system.h"
#include "m_argv.h"

void D_DoomMain(void);
void I_Init(void);
FAR uint8_t *bao1x_scr_fb(void);
void bao1x_scr_arrow(bool on);

static volatile bool g_ran;

bool doom_has_run(void)
{
  return g_ran;
}

void nx_doom_quit(void)
{
  bao1x_scr_arrow(true);
  exit(0);
}

int main(int argc, FAR char *argv[])
{
  if (g_ran)
    {
      printf("Doom runs once a boot. Reset the board to play again.\n");
      return 1;
    }

  if (memcmp((const void *)DOOM_WHX_RRAM, "IWHX", 4) != 0)
    {
      printf("The Doom data is not installed. Open Doom on the desktop with "
             "doom1.whx on the USB drive.\n");
      return 1;
    }

  if (bao1x_scr_fb() == NULL)
    {
      printf("Doom needs the VGA screen.\n");
      return 1;
    }

  g_ran = true;
  bao1x_scr_arrow(false);
  I_Init();
  D_DoomMain();
  return 0;
}
