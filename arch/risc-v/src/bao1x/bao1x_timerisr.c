/*
 * bao1x_timerisr.c
 * Armstrong Subero
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 */

#include <nuttx/config.h>

#include <stdint.h>
#include <time.h>
#include <debug.h>

#include <nuttx/arch.h>
#include <nuttx/clock.h>
#include <arch/board/board.h>

#include "riscv_internal.h"
#include "bao1x.h"

#define TT_HZ         100000
#define TT_PER_TICK   (TT_HZ / TICK_PER_SEC)
#define TT_REG(off)   (BAO1X_TICKTIMER_BASE + (off))

static uint64_t g_last;

static uint64_t bao1x_counter(void)
{
  uint32_t hi_a;
  uint32_t hi_b;
  uint32_t lo;

  do
    {
      hi_a = getreg32(TT_REG(BAO1X_TT_TIME1));
      lo = getreg32(TT_REG(BAO1X_TT_TIME0));
      hi_b = getreg32(TT_REG(BAO1X_TT_TIME1));
    }
  while (hi_a != hi_b);

  return ((uint64_t)hi_b << 32) | lo;
}

static void bao1x_setalarm(uint64_t target)
{
  putreg32(0, TT_REG(BAO1X_TT_EV_ENABLE));
  putreg32((uint32_t)(target >> 32), TT_REG(BAO1X_TT_TARGET1));
  putreg32((uint32_t)target, TT_REG(BAO1X_TT_TARGET0));
  putreg32(1, TT_REG(BAO1X_TT_EV_PENDING));
  __asm__ volatile("fence");
  putreg32(1, TT_REG(BAO1X_TT_EV_ENABLE));
}

static int bao1x_timerisr(int irq, void *context, void *arg)
{
  uint64_t now;

  putreg32(0, TT_REG(BAO1X_TT_EV_ENABLE));

  now = bao1x_counter();
  while (now - g_last >= TT_PER_TICK)
    {
      g_last += TT_PER_TICK;
      nxsched_process_timer();
    }

  bao1x_setalarm(g_last + TT_PER_TICK);

  return OK;
}

void up_timer_initialize(void)
{
  uint64_t start;
  uint32_t spins = 0;

  putreg32(0, TT_REG(BAO1X_TT_EV_ENABLE));
  putreg32(BAO1X_CPU_HZ / TT_HZ - 1, TT_REG(BAO1X_TT_CLOCKS));
  putreg32(1, TT_REG(BAO1X_TT_CONTROL));

  /* Let the counter move twice so the baseline is taken at the new rate. */

  start = bao1x_counter();
  while (bao1x_counter() - start < 2 && spins < 2000000)
    {
      spins++;
    }

  g_last = bao1x_counter();

  irq_attach(BAO1X_IRQ_TICKTIMER, bao1x_timerisr, NULL);
  bao1x_setalarm(g_last + TT_PER_TICK);
  up_enable_irq(BAO1X_IRQ_TICKTIMER);
}
