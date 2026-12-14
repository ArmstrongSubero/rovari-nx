/****************************************************************************
 * arch/risc-v/src/bao1x/bao1x_gpio.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <stdbool.h>
#include <stdint.h>

#include <nuttx/irq.h>

#include "bao1x.h"

static void bao1x_setbit(uintptr_t addr, int pin, bool set)
{
  uint32_t val = getreg32(addr);

  if (set)
    {
      val |= 1u << pin;
    }
  else
    {
      val &= ~(1u << pin);
    }

  putreg32(val, addr);
}

/* Set a pin's function, output enable and pull up. af 0 is GPIO. */

void bao1x_configpin(int port, int pin, int af, bool output, bool pullup)
{
  uintptr_t afreg = BAO1X_IOX_BASE + BAO1X_IOX_AFSEL +
                    (port * 2 + (pin >> 3)) * 4;
  int shift = (pin & 7) * 2;
  irqstate_t flags = up_irq_save();
  uint32_t val = getreg32(afreg);

  val &= ~(3u << shift);
  val |= (uint32_t)af << shift;
  putreg32(val, afreg);

  bao1x_setbit(BAO1X_IOX_BASE + BAO1X_IOX_OE + port * 4, pin, output);
  bao1x_setbit(BAO1X_IOX_BASE + BAO1X_IOX_PU + port * 4, pin, pullup);
  up_irq_restore(flags);
}
