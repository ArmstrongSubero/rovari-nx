/****************************************************************************
 * arch/risc-v/src/bao1x/bao1x_start.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * The CPU clock is left as boot1 set it, 350 MHz. The clock unit is in
 * the boot chain register region and is not touched here.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <stdint.h>

#include <nuttx/init.h>
#include <arch/board/board.h>

#include "bao1x.h"

void __bao1x_start(void)
{
  const uint32_t *src;
  uint32_t *dest;

  for (dest = (uint32_t *)_sbss; dest < (uint32_t *)_ebss; )
    {
      *dest++ = 0;
    }

  for (src = (const uint32_t *)_eronly, dest = (uint32_t *)_sdata;
       dest < (uint32_t *)_edata; )
    {
      *dest++ = *src++;
    }

  bao1x_lowsetup();
  riscv_lowputc('A');

#ifdef USE_EARLYSERIALINIT
  riscv_earlyserialinit();
#endif

  bao1x_boardinitialize();
  riscv_lowputc('B');

  nx_start();

  for (; ; );
}
