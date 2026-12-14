/*
 * bao1x_usbhost.h
 * Armstrong Subero
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __ARCH_RISCV_SRC_BAO1X_BAO1X_USBHOST_H
#define __ARCH_RISCV_SRC_BAO1X_BAO1X_USBHOST_H

#include <nuttx/config.h>
#include <stdint.h>

#include <nuttx/usb/usbhost.h>

int bao1x_usbhost_load(FAR const uint8_t *dp, FAR const uint8_t *dm,
                       int nports);

FAR struct usbhost_connection_s *bao1x_usbhost_initialize(void);

#endif /* __ARCH_RISCV_SRC_BAO1X_BAO1X_USBHOST_H */
