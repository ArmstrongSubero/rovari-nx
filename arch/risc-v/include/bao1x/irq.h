/*
 * irq.h
 * Armstrong Subero
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * Every source arrives as the machine external interrupt.
 */

#ifndef __ARCH_RISCV_INCLUDE_BAO1X_IRQ_H
#define __ARCH_RISCV_INCLUDE_BAO1X_IRQ_H

#define BAO1X_IRQ_ARRAYS        20
#define BAO1X_IRQ_ARRAY_EVENTS  16
#define BAO1X_IRQ_LINES         32

#define BAO1X_IRQ_ARRAY_BASE    (RISCV_IRQ_MEXT + 1)
#define BAO1X_IRQ_LINE_BASE     (BAO1X_IRQ_ARRAY_BASE + \
                                 BAO1X_IRQ_ARRAYS * BAO1X_IRQ_ARRAY_EVENTS)

#define BAO1X_IRQ_EVENT(a, e)   (BAO1X_IRQ_ARRAY_BASE + \
                                 (a) * BAO1X_IRQ_ARRAY_EVENTS + (e))
#define BAO1X_IRQ_LINE(l)       (BAO1X_IRQ_LINE_BASE + (l) - BAO1X_IRQ_ARRAYS)

#define BAO1X_IRQ_UART2_TX      BAO1X_IRQ_EVENT(5, 9)
#define BAO1X_IRQ_UART2_RX      BAO1X_IRQ_EVENT(5, 10)
#define BAO1X_IRQ_TICKTIMER     BAO1X_IRQ_LINE(20)

#define NR_IRQS                 (BAO1X_IRQ_LINE_BASE + \
                                 BAO1X_IRQ_LINES - BAO1X_IRQ_ARRAYS)

#endif /* __ARCH_RISCV_INCLUDE_BAO1X_IRQ_H */
