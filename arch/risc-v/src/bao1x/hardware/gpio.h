/*
 * gpio.h
 * Armstrong Subero
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __ARCH_RISCV_SRC_BAO1X_HARDWARE_GPIO_H
#define __ARCH_RISCV_SRC_BAO1X_HARDWARE_GPIO_H

#include <stdint.h>

#define GPIO_PORT_A     0
#define GPIO_PORT_B     1
#define GPIO_PORT_C     2

#define GPIO_IOX_BASE   0x5012f000u
#define GPIO_IOX_PU     0x160u          /* pull up enables, one word a port */

static inline void gpio_disable_pulls(unsigned port, unsigned pin)
{
  volatile uint32_t *reg = (volatile uint32_t *)(GPIO_IOX_BASE + GPIO_IOX_PU + port * 4u);

  *reg &= ~(1u << pin);
}

#endif /* __ARCH_RISCV_SRC_BAO1X_HARDWARE_GPIO_H */
