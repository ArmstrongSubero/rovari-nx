/****************************************************************************
 * arch/risc-v/src/bao1x/bao1x_memorymap.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 ****************************************************************************/

#ifndef __ARCH_RISCV_SRC_BAO1X_BAO1X_MEMORYMAP_H
#define __ARCH_RISCV_SRC_BAO1X_BAO1X_MEMORYMAP_H

#include "riscv_common_memorymap.h"
#include "hardware/bao1x_memorymap.h"

#ifndef __ASSEMBLY__
#  define BAO1X_IDLESTACK_BASE  (uintptr_t)_ebss
#else
#  define BAO1X_IDLESTACK_BASE  _ebss
#endif

#define BAO1X_IDLESTACK_TOP     (BAO1X_IDLESTACK_BASE + SMP_STACK_SIZE)

#endif /* __ARCH_RISCV_SRC_BAO1X_BAO1X_MEMORYMAP_H */
