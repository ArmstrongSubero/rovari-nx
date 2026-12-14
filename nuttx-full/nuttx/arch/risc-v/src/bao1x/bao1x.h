/****************************************************************************
 * arch/risc-v/src/bao1x/bao1x.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 ****************************************************************************/

#ifndef __ARCH_RISCV_SRC_BAO1X_BAO1X_H
#define __ARCH_RISCV_SRC_BAO1X_BAO1X_H

#include <nuttx/config.h>

#include <stdbool.h>
#include <stdint.h>

#include "riscv_internal.h"
#include "chip.h"

#define BAO1X_PORT_A  0
#define BAO1X_PORT_B  1
#define BAO1X_PORT_C  2
#define BAO1X_PORT_D  3
#define BAO1X_PORT_E  4
#define BAO1X_PORT_F  5

#ifndef __ASSEMBLY__

void bao1x_lowsetup(void);
void bao1x_boardinitialize(void);
void bao1x_configpin(int port, int pin, int af, bool output, bool pullup);

#endif /* __ASSEMBLY__ */
#endif /* __ARCH_RISCV_SRC_BAO1X_BAO1X_H */
