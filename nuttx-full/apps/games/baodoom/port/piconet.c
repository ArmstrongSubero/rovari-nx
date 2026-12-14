/****************************************************************************
 * apps/games/baodoom/port/piconet.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * RP2040 Doom's I2C network game, which the Dabao does not have: single
 * player only.
 *
 ****************************************************************************/

#include "doomport.h"
#include "doomtype.h"
#include "piconet.h"

boolean net_client_connected;

void piconet_init(void)
{
}

void piconet_start_host(int8_t deathmatch, int8_t epi, int8_t skill)
{
}

void piconet_start_client(void)
{
}

void piconet_stop(void)
{
}

bool piconet_client_check_for_dropped_connection(void)
{
  return false;
}

void piconet_start_game(void)
{
}

int piconet_get_lobby_state(lobby_state_t *state)
{
  memset(state, 0, sizeof(*state));
  state->status = lobby_no_connection;
  return 0;
}

void piconet_new_local_tic(int tic)
{
}

int piconet_maybe_recv_tic(int fromtic)
{
  return fromtic;
}
