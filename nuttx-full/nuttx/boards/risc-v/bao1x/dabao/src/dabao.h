/****************************************************************************
 * boards/risc-v/bao1x/dabao/src/dabao.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 ****************************************************************************/

#ifndef __BOARDS_RISCV_BAO1X_DABAO_SRC_DABAO_H
#define __BOARDS_RISCV_BAO1X_DABAO_SRC_DABAO_H

#include <nuttx/config.h>

int bao1x_bringup(void);

#ifdef CONFIG_BAO1X_BIO
int bao1x_bio_start(void);
#endif

#endif /* __BOARDS_RISCV_BAO1X_DABAO_SRC_DABAO_H */
