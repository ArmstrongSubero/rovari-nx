/****************************************************************************
 * arch/risc-v/src/bao1x/bao1x_irq.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * CSR 0xFC0 shows which of the 32 CPU lines are raised and enabled, CSR
 * 0xBC0 enables them. Lines 0 to 19 are event arrays with their own
 * pending and enable registers. An array event is acknowledged here before
 * its handler runs, so a handler for a level source must quiet the source
 * itself.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <stdint.h>
#include <assert.h>
#include <debug.h>

#include <nuttx/arch.h>
#include <nuttx/irq.h>

#include "riscv_internal.h"
#include "bao1x.h"

static const uintptr_t g_array_base[BAO1X_IRQ_ARRAYS] =
{
  0xe0004000, 0xe0005000, 0xe0010000, 0xe0011000, 0xe0012000,
  0xe0013000, 0xe0014000, 0xe0015000, 0xe0016000, 0xe0017000,
  0xe0006000, 0xe0007000, 0xe0008000, 0xe0009000, 0xe000a000,
  0xe000b000, 0xe000c000, 0xe000d000, 0xe000e000, 0xe000f000
};

static inline bool bao1x_isevent(int irq)
{
  return irq >= BAO1X_IRQ_ARRAY_BASE && irq < BAO1X_IRQ_LINE_BASE;
}

void up_irqinitialize(void)
{
  int i;

  up_irq_save();

  WRITE_CSR(BAO1X_CSR_MIM, 0);

  for (i = 0; i < BAO1X_IRQ_ARRAYS; i++)
    {
      putreg32(0, g_array_base[i] + BAO1X_EV_ENABLE);
      putreg32(0xffff, g_array_base[i] + BAO1X_EV_PENDING);
    }

#if defined(CONFIG_STACK_COLORATION) && CONFIG_ARCH_INTERRUPTSTACK > 15
  riscv_stack_color(g_intstackalloc, CONFIG_ARCH_INTERRUPTSTACK & ~15);
#endif

  riscv_exception_attach();

#ifndef CONFIG_SUPPRESS_INTERRUPTS
  up_irq_enable();
#endif
}

void up_enable_irq(int irq)
{
  irqstate_t flags;

  if (irq == RISCV_IRQ_MSOFT)
    {
      SET_CSR(CSR_MIE, MIE_MSIE);
    }
  else if (irq == RISCV_IRQ_MTIMER)
    {
      SET_CSR(CSR_MIE, MIE_MTIE);
    }
  else if (bao1x_isevent(irq))
    {
      int array = (irq - BAO1X_IRQ_ARRAY_BASE) / BAO1X_IRQ_ARRAY_EVENTS;
      int bit = (irq - BAO1X_IRQ_ARRAY_BASE) % BAO1X_IRQ_ARRAY_EVENTS;
      uintptr_t base = g_array_base[array];

      flags = up_irq_save();
      putreg32(getreg32(base + BAO1X_EV_ENABLE) | (1u << bit),
               base + BAO1X_EV_ENABLE);
      SET_CSR(BAO1X_CSR_MIM, 1u << array);
      up_irq_restore(flags);
    }
  else if (irq >= BAO1X_IRQ_LINE_BASE && irq < NR_IRQS)
    {
      SET_CSR(BAO1X_CSR_MIM,
              1u << (irq - BAO1X_IRQ_LINE_BASE + BAO1X_IRQ_ARRAYS));
    }
}

void up_disable_irq(int irq)
{
  irqstate_t flags;

  if (irq == RISCV_IRQ_MSOFT)
    {
      CLEAR_CSR(CSR_MIE, MIE_MSIE);
    }
  else if (irq == RISCV_IRQ_MTIMER)
    {
      CLEAR_CSR(CSR_MIE, MIE_MTIE);
    }
  else if (bao1x_isevent(irq))
    {
      int array = (irq - BAO1X_IRQ_ARRAY_BASE) / BAO1X_IRQ_ARRAY_EVENTS;
      int bit = (irq - BAO1X_IRQ_ARRAY_BASE) % BAO1X_IRQ_ARRAY_EVENTS;
      uintptr_t base = g_array_base[array];
      uint32_t enable;

      flags = up_irq_save();
      enable = getreg32(base + BAO1X_EV_ENABLE) & ~(1u << bit);
      putreg32(enable, base + BAO1X_EV_ENABLE);
      if (enable == 0)
        {
          CLEAR_CSR(BAO1X_CSR_MIM, 1u << array);
        }

      up_irq_restore(flags);
    }
  else if (irq >= BAO1X_IRQ_LINE_BASE && irq < NR_IRQS)
    {
      CLEAR_CSR(BAO1X_CSR_MIM,
                1u << (irq - BAO1X_IRQ_LINE_BASE + BAO1X_IRQ_ARRAYS));
    }
}

irqstate_t up_irq_enable(void)
{
  SET_CSR(CSR_MIE, MIE_MEIE);
  return READ_AND_SET_CSR(CSR_MSTATUS, MSTATUS_MIE);
}

/* Raise an array event from software, as if its source had fired. */

void bao1x_irq_trigger(int irq)
{
  if (bao1x_isevent(irq))
    {
      int array = (irq - BAO1X_IRQ_ARRAY_BASE) / BAO1X_IRQ_ARRAY_EVENTS;
      int bit = (irq - BAO1X_IRQ_ARRAY_BASE) % BAO1X_IRQ_ARRAY_EVENTS;

      putreg32(1u << bit, g_array_base[array] + BAO1X_EV_SOFT);
    }
}

void *riscv_dispatch_irq(uintptr_t vector, uintreg_t *regs)
{
  int irq = (vector >> 27) | (vector & 0xf);
  uint32_t lines;

  if (irq != RISCV_IRQ_MEXT)
    {
      return riscv_doirq(irq, regs);
    }

  lines = READ_CSR(BAO1X_CSR_MIP);

  while (lines != 0)
    {
      int line = __builtin_ctz(lines);
      uintptr_t base;
      uint32_t events;

      lines &= ~(1u << line);

      if (line >= BAO1X_IRQ_ARRAYS)
        {
          regs = riscv_doirq(BAO1X_IRQ_LINE(line), regs);
          continue;
        }

      base = g_array_base[line];
      events = getreg32(base + BAO1X_EV_PENDING) &
               getreg32(base + BAO1X_EV_ENABLE);

      while (events != 0)
        {
          int bit = __builtin_ctz(events);

          events &= ~(1u << bit);
          putreg32(1u << bit, base + BAO1X_EV_PENDING);
          regs = riscv_doirq(BAO1X_IRQ_EVENT(line, bit), regs);
        }
    }

  return regs;
}
