/****************************************************************************
 * apps/games/baodoom/port/i_sound.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * No sound output on the Dabao yet: the sound calls Doom makes do nothing.
 *
 ****************************************************************************/

#include "doomport.h"
#include "doomtype.h"
#include "i_sound.h"

isb_int8_t snd_pitchshift = 0;

void I_InitSound(boolean use_sfx_prefix)
{
}

void I_BindSoundVariables(void)
{
}

int I_GetSfxLumpNum(should_be_const sfxinfo_t *sfxinfo)
{
  return 0;
}

void I_UpdateSound(void)
{
}

void I_UpdateSoundParams(int channel, int vol, int sep)
{
}

int I_StartSound(should_be_const sfxinfo_t *sfxinfo, int channel, int vol,
                 int sep, int pitch)
{
  return channel;
}

void I_StopSound(int channel)
{
}

boolean I_SoundIsPlaying(int channel)
{
  return false;
}

void I_PrecacheSounds(should_be_const sfxinfo_t *sounds, int num_sounds)
{
}

void I_SetOPLDriverVer(opl_driver_ver_t ver)
{
}

void I_InitMusic(void)
{
}

void I_SetMusicVolume(int volume)
{
}

void I_PauseSong(void)
{
}

void I_ResumeSong(void)
{
}

void *I_RegisterSong(should_be_const void *data, int len)
{
  return (void *)1;
}

void I_UnRegisterSong(void *handle)
{
}

void I_PlaySong(void *handle, boolean looping)
{
}

void I_StopSong(void)
{
}

void panic_unsupported(void)
{
  panic("unsupported");
}
