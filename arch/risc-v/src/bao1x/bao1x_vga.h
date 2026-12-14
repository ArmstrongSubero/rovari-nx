/*
 * bao1x_vga.h
 * Armstrong Subero
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __ARCH_RISCV_SRC_BAO1X_BAO1X_VGA_H
#define __ARCH_RISCV_SRC_BAO1X_BAO1X_VGA_H

#include <nuttx/config.h>
#include <stdbool.h>
#include <stdint.h>

int bao1x_vgacon_register(void);

int bao1x_vga_load(void);
void bao1x_vga_started(void);

FAR uint8_t *bao1x_vga_framebuffer(void);

/* The frame and console without the VGA cores (CONFIG_BAO1X_VGA_HEADLESS) */

int bao1x_vga_headless(void);

FAR uint8_t *bao1x_scr_fb(void);
void bao1x_scr_lock(void);
void bao1x_scr_unlock(void);
void bao1x_scr_arrow(bool on);
void bao1x_scr_mouse(FAR int *x, FAR int *y, FAR int *buttons);
void bao1x_scr_text(int x, int y, FAR const char *str, int fg, int bg,
                    int scale);
void bao1x_term_place(int x, int y, int cols, int rows, bool visible);
void bao1x_input_hooks(FAR int (*key)(int key),
                       FAR void (*mouse)(int x, int y, int buttons));
int bao1x_key_event(void);
void bao1x_key_flush(void);
void bao1x_term_input(FAR const char *buf, int n);

#endif /* __ARCH_RISCV_SRC_BAO1X_BAO1X_VGA_H */
