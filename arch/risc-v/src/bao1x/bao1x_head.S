/*
 * bao1x_head.S
 * Armstrong Subero
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 */

#include <nuttx/config.h>

#include <arch/irq.h>

#include "chip.h"
#include "riscv_internal.h"

  .extern __trap_vec

  .section .entry, "ax"
  .option push
  .option norvc
  .global _entry
_entry:
  j     __start
  .org  0x100
  j     __start
  .option pop

  .section .text
  .global __start

__start:
  csrci CSR_MSTATUS, 0x8
  csrw  CSR_MIE, zero
  csrw  BAO1X_CSR_MIM, zero

  la    sp, BAO1X_IDLESTACK_TOP

  la    t0, __trap_vec
  csrw  CSR_MTVEC, t0

  jal   x1, __bao1x_start

  .global _init
  .global _fini

_init:
_fini:
  ret
