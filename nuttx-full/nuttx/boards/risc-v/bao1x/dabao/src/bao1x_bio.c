/****************************************************************************
 * boards/risc-v/bao1x/dabao/src/bao1x_bio.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * Starts the BIO: VGA on cores 0 to 2 and the USB host sockets on core 3.
 * Starting cores stops the ones running, so every program is loaded first
 * and the cores all start together.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <debug.h>
#include <errno.h>
#include <stdint.h>

#include <nuttx/usb/usbhost.h>

#include "hardware/bio.h"
#include "dabao.h"

#ifdef CONFIG_BAO1X_USBHOST
#  include "bao1x_usbhost.h"
#endif

#ifdef CONFIG_BAO1X_VGA
#  include "bao1x_vga.h"
#endif

#ifdef CONFIG_BAO1X_USBHOST
static const uint8_t g_dp[3] =
{
  11, 1, 16                     /* PB11, PB1, PC0 */
};

static const uint8_t g_dm[3] =
{
  12, 2, 17                     /* PB12, PB2, PC1 */
};
#endif

int bao1x_bio_start(void)
{
  uint32_t cores = 0;
  int ret;

  /* bio_init writes the CGU clock select for 700 MHz */

  if (bio_init(700000000u) != 0)
    {
      serr("ERROR: bio_init failed\n");
      return -EIO;
    }

#if defined(CONFIG_BAO1X_VGA) && !defined(CONFIG_BAO1X_VGA_HEADLESS)
  ret = bao1x_vga_load();
  if (ret < 0)
    {
      serr("ERROR: VGA load failed: %d\n", ret);
    }
  else
    {
      cores |= 0x7;
    }
#endif

#ifdef CONFIG_BAO1X_USBHOST
  ret = bao1x_usbhost_load(g_dp, g_dm, CONFIG_DABAO_USB_SOCKETS);
  if (ret < 0)
    {
      serr("ERROR: USB host load failed: %d\n", ret);
    }
  else
    {
      cores |= 0x8;
    }
#endif

  if (cores == 0)
    {
      return -EIO;
    }

  bio_start_cores(cores);

#if defined(CONFIG_BAO1X_VGA) && !defined(CONFIG_BAO1X_VGA_HEADLESS)
  if (cores & 0x7)
    {
      bao1x_vga_started();
    }
#elif defined(CONFIG_BAO1X_VGA)
  bao1x_vga_headless();
#endif

#ifdef CONFIG_BAO1X_USBHOST
  if (cores & 0x8)
    {
      FAR struct usbhost_connection_s *conn;

      /* The class drivers are registered by usbhost_drivers_initialize
       * in drivers_initialize.
       */

      conn = bao1x_usbhost_initialize();
      if (conn == NULL)
        {
          serr("ERROR: USB host did not start\n");
          return -EIO;
        }

      ret = usbhost_waiter_initialize(conn);
      if (ret < 0)
        {
          serr("ERROR: usbhost_waiter_initialize: %d\n", ret);
          return ret;
        }
    }
#endif

  return OK;
}
