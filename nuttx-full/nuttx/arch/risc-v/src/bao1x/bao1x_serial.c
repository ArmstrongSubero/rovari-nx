/****************************************************************************
 * arch/risc-v/src/bao1x/bao1x_serial.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * UDMA UART. Transmit goes through a DMA channel that can only read from
 * IFRAM, so each character is staged in a one byte buffer there. The
 * transmit event fires when the last byte has been handed to the shifter,
 * one byte time before the line is idle. Receive raises one event per
 * character.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <sys/types.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <debug.h>

#include <nuttx/irq.h>
#include <nuttx/arch.h>
#include <nuttx/serial/serial.h>
#include <arch/board/board.h>

#include "riscv_internal.h"
#include "bao1x.h"

#ifdef CONFIG_BAO1X_VGA_CONSOLE
#  include "bao1x_vga.h"
#endif

#ifdef CONFIG_BAO1X_UART2

#define UART_GATE      2
#define UART_SPINS     4000000u

#ifndef CONFIG_UART2_BAUD
#  define CONFIG_UART2_BAUD 115200
#endif

struct bao1x_uart_s
{
  uintptr_t base;
  uint32_t  baud;
  uint32_t  setup;
  int       txirq;
  int       rxirq;
  uint8_t  *txbuf;
};

void bao1x_irq_trigger(int irq);

static int  bao1x_setup(struct uart_dev_s *dev);
static void bao1x_shutdown(struct uart_dev_s *dev);
static int  bao1x_attach(struct uart_dev_s *dev);
static void bao1x_detach(struct uart_dev_s *dev);
static int  bao1x_interrupt(int irq, void *context, void *arg);
static int  bao1x_ioctl(struct file *filep, int cmd, unsigned long arg);
static int  bao1x_receive(struct uart_dev_s *dev, unsigned int *status);
static void bao1x_rxint(struct uart_dev_s *dev, bool enable);
static bool bao1x_rxavailable(struct uart_dev_s *dev);
static void bao1x_send(struct uart_dev_s *dev, int ch);
static void bao1x_txint(struct uart_dev_s *dev, bool enable);
static bool bao1x_txready(struct uart_dev_s *dev);
static bool bao1x_txempty(struct uart_dev_s *dev);

static const struct uart_ops_s g_uart_ops =
{
  .setup       = bao1x_setup,
  .shutdown    = bao1x_shutdown,
  .attach      = bao1x_attach,
  .detach      = bao1x_detach,
  .ioctl       = bao1x_ioctl,
  .receive     = bao1x_receive,
  .rxint       = bao1x_rxint,
  .rxavailable = bao1x_rxavailable,
  .send        = bao1x_send,
  .txint       = bao1x_txint,
  .txready     = bao1x_txready,
  .txempty     = bao1x_txempty,
};

static uint8_t g_uart2dma[4] locate_data(".ifram0");
static char g_uart2rxbuffer[CONFIG_UART2_RXBUFSIZE];
static char g_uart2txbuffer[CONFIG_UART2_TXBUFSIZE];

static struct bao1x_uart_s g_uart2priv =
{
  .base  = BAO1X_UART2_BASE,
  .baud  = CONFIG_UART2_BAUD,
  .txirq = BAO1X_IRQ_UART2_TX,
  .rxirq = BAO1X_IRQ_UART2_RX,
  .txbuf = g_uart2dma,
};

static uart_dev_t g_uart2port =
{
#if defined(CONFIG_UART2_SERIAL_CONSOLE) && !defined(CONFIG_BAO1X_VGA_CONSOLE)
  .isconsole = 1,
#endif
  .recv      =
  {
    .size    = CONFIG_UART2_RXBUFSIZE,
    .buffer  = g_uart2rxbuffer,
  },
  .xmit      =
  {
    .size    = CONFIG_UART2_TXBUFSIZE,
    .buffer  = g_uart2txbuffer,
  },
  .ops       = &g_uart_ops,
  .priv      = &g_uart2priv,
};

static bool bao1x_dmaidle(struct bao1x_uart_s *priv)
{
  return (getreg32(priv->base + BAO1X_UDMA_TX_CFG) & BAO1X_UDMA_CFG_EN) == 0;
}

static bool bao1x_txidle(struct bao1x_uart_s *priv)
{
  return bao1x_dmaidle(priv) &&
         (getreg32(priv->base + BAO1X_UART_STATUS) & BAO1X_UART_TX_BUSY) == 0;
}

static void bao1x_txstart(struct bao1x_uart_s *priv, int ch)
{
  priv->txbuf[0] = (uint8_t)ch;
  __asm__ volatile("fence");
  putreg32((uintptr_t)priv->txbuf, priv->base + BAO1X_UDMA_TX_SADDR);
  putreg32(1, priv->base + BAO1X_UDMA_TX_SIZE);
  putreg32(BAO1X_UDMA_CFG_EN, priv->base + BAO1X_UDMA_TX_CFG);
}

static void bao1x_hwsetup(struct bao1x_uart_s *priv)
{
  uint32_t div = (BAO1X_PERCLK_HZ + priv->baud / 2) / priv->baud;

  putreg32(getreg32(BAO1X_UDMA_CTRL_BASE) | (1u << UART_GATE),
           BAO1X_UDMA_CTRL_BASE);

  bao1x_configpin(BAO1X_PORT_B, 14, 1, true, false);
  bao1x_configpin(BAO1X_PORT_B, 13, 1, false, true);

  priv->setup = BAO1X_UART_SETUP_8N1 | (div << 16);

  putreg32(0, priv->base + BAO1X_UART_IRQ_EN);
  putreg32(0, priv->base + BAO1X_UART_SETUP);
  __asm__ volatile("fence");
  putreg32(priv->setup | BAO1X_UART_SETUP_POLL,
           priv->base + BAO1X_UART_SETUP);
  __asm__ volatile("fence");
}

static int bao1x_setup(struct uart_dev_s *dev)
{
  struct bao1x_uart_s *priv = dev->priv;

  if (priv->setup == 0)
    {
      bao1x_hwsetup(priv);
    }

  return OK;
}

static void bao1x_shutdown(struct uart_dev_s *dev)
{
  bao1x_rxint(dev, false);
  bao1x_txint(dev, false);
}

static int bao1x_attach(struct uart_dev_s *dev)
{
  struct bao1x_uart_s *priv = dev->priv;
  int ret;

  ret = irq_attach(priv->txirq, bao1x_interrupt, dev);
  if (ret == OK)
    {
      ret = irq_attach(priv->rxirq, bao1x_interrupt, dev);
    }

  return ret;
}

static void bao1x_detach(struct uart_dev_s *dev)
{
  struct bao1x_uart_s *priv = dev->priv;

  up_disable_irq(priv->txirq);
  up_disable_irq(priv->rxirq);
  irq_detach(priv->txirq);
  irq_detach(priv->rxirq);
}

static int bao1x_interrupt(int irq, void *context, void *arg)
{
  struct uart_dev_s *dev = arg;
  struct bao1x_uart_s *priv = dev->priv;

  if (irq == priv->rxirq)
    {
      uart_recvchars(dev);
    }
  else if (bao1x_dmaidle(priv))
    {
      uart_xmitchars(dev);
    }

  return OK;
}

static int bao1x_ioctl(struct file *filep, int cmd, unsigned long arg)
{
  return -ENOTTY;
}

static int bao1x_receive(struct uart_dev_s *dev, unsigned int *status)
{
  struct bao1x_uart_s *priv = dev->priv;

  if (status != NULL)
    {
      *status = 0;
    }

  return getreg32(priv->base + BAO1X_UART_DATA) & 0xff;
}

static void bao1x_rxint(struct uart_dev_s *dev, bool enable)
{
  struct bao1x_uart_s *priv = dev->priv;
  irqstate_t flags = enter_critical_section();

  if (enable)
    {
#ifndef CONFIG_SUPPRESS_SERIAL_INTS
      putreg32(BAO1X_UART_IRQ_RX, priv->base + BAO1X_UART_IRQ_EN);
      putreg32(priv->setup, priv->base + BAO1X_UART_SETUP);
      up_enable_irq(priv->rxirq);
      if (bao1x_rxavailable(dev))
        {
          bao1x_irq_trigger(priv->rxirq);
        }
#endif
    }
  else
    {
      up_disable_irq(priv->rxirq);
      putreg32(priv->setup | BAO1X_UART_SETUP_POLL,
               priv->base + BAO1X_UART_SETUP);
      putreg32(0, priv->base + BAO1X_UART_IRQ_EN);
    }

  leave_critical_section(flags);
}

static bool bao1x_rxavailable(struct uart_dev_s *dev)
{
  struct bao1x_uart_s *priv = dev->priv;

  return (getreg32(priv->base + BAO1X_UART_VALID) & 1) != 0;
}

static void bao1x_send(struct uart_dev_s *dev, int ch)
{
  bao1x_txstart(dev->priv, ch);
}

static void bao1x_txint(struct uart_dev_s *dev, bool enable)
{
  struct bao1x_uart_s *priv = dev->priv;
  irqstate_t flags = enter_critical_section();

  if (enable)
    {
#ifndef CONFIG_SUPPRESS_SERIAL_INTS
      up_enable_irq(priv->txirq);
      uart_xmitchars(dev);
#endif
    }
  else
    {
      up_disable_irq(priv->txirq);
    }

  leave_critical_section(flags);
}

static bool bao1x_txready(struct uart_dev_s *dev)
{
  return bao1x_dmaidle(dev->priv);
}

static bool bao1x_txempty(struct uart_dev_s *dev)
{
  return bao1x_txidle(dev->priv);
}

/* Polled output, used before the driver is up and for low level prints. */

void bao1x_lowsetup(void)
{
  bao1x_hwsetup(&g_uart2priv);
}

void riscv_lowputc(char ch)
{
  struct bao1x_uart_s *priv = &g_uart2priv;
  irqstate_t flags;
  uint32_t spins;

  for (spins = 0; !bao1x_txidle(priv) && spins < UART_SPINS; spins++)
    {
    }

  flags = up_irq_save();
  bao1x_txstart(priv, ch);
  up_irq_restore(flags);

  for (spins = 0; !bao1x_txidle(priv) && spins < UART_SPINS; spins++)
    {
    }
}

#ifdef USE_EARLYSERIALINIT
void riscv_earlyserialinit(void)
{
  bao1x_setup(&g_uart2port);
}
#endif

void riscv_serialinit(void)
{
#if defined(CONFIG_BAO1X_VGA_CONSOLE)
  /* The console is the screen and this UART together (bao1x_vga.c) */

  bao1x_vgacon_register();
#elif defined(CONFIG_UART2_SERIAL_CONSOLE)
  uart_register("/dev/console", &g_uart2port);
#endif
  uart_register("/dev/ttyS0", &g_uart2port);
}

void up_putc(int ch)
{
  riscv_lowputc(ch);
}

#endif /* CONFIG_BAO1X_UART2 */
