/****************************************************************************
 * arch/risc-v/src/bao1x/hardware/bao1x_memorymap.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 ****************************************************************************/

#ifndef __ARCH_RISCV_SRC_BAO1X_HARDWARE_BAO1X_MEMORYMAP_H
#define __ARCH_RISCV_SRC_BAO1X_HARDWARE_BAO1X_MEMORYMAP_H

#define BAO1X_IFRAM0_BASE       0x50000000
#define BAO1X_UDMA_CTRL_BASE    0x50100000
#define BAO1X_UART2_BASE        0x50103000
#define BAO1X_IOX_BASE          0x5012f000
#define BAO1X_RRAM_BASE         0x60000000
#define BAO1X_SRAM_BASE         0x61000000
#define BAO1X_TICKTIMER_BASE    0xe001b000

#define BAO1X_CPU_HZ            350000000
#define BAO1X_PERCLK_HZ         99000000

/* CPU interrupt CSRs */

#define BAO1X_CSR_MIM           0xbc0
#define BAO1X_CSR_MIP           0xfc0

/* Event array registers */

#define BAO1X_EV_SOFT           0x00
#define BAO1X_EV_PENDING        0x10
#define BAO1X_EV_ENABLE         0x14

/* UDMA channel and UART registers */

#define BAO1X_UDMA_TX_SADDR     0x10
#define BAO1X_UDMA_TX_SIZE      0x14
#define BAO1X_UDMA_TX_CFG       0x18
#define BAO1X_UART_STATUS       0x20
#define BAO1X_UART_SETUP        0x24
#define BAO1X_UART_IRQ_EN       0x2c
#define BAO1X_UART_VALID        0x30
#define BAO1X_UART_DATA         0x34

#define BAO1X_UDMA_CFG_EN       (1 << 4)
#define BAO1X_UART_TX_BUSY      (1 << 0)
#define BAO1X_UART_SETUP_8N1    0x0306
#define BAO1X_UART_SETUP_POLL   (1 << 4)
#define BAO1X_UART_IRQ_RX       (1 << 0)

/* TickTimer registers */

#define BAO1X_TT_CONTROL        0x00
#define BAO1X_TT_TIME1          0x04
#define BAO1X_TT_TIME0          0x08
#define BAO1X_TT_TARGET1        0x0c
#define BAO1X_TT_TARGET0        0x10
#define BAO1X_TT_EV_PENDING     0x18
#define BAO1X_TT_EV_ENABLE      0x1c
#define BAO1X_TT_CLOCKS         0x20

/* IO block registers */

#define BAO1X_IOX_AFSEL         0x000
#define BAO1X_IOX_OE            0x148
#define BAO1X_IOX_PU            0x160

#endif /* __ARCH_RISCV_SRC_BAO1X_HARDWARE_BAO1X_MEMORYMAP_H */
