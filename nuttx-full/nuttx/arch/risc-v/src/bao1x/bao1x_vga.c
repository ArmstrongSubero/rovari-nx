/****************************************************************************
 * arch/risc-v/src/bao1x/bao1x_vga.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * VGA on BIO cores 0 to 2, and a console on it.
 *
 * 640x480 at 60 Hz with 64 colours, as the Dabao SDK example bio_vga
 * makes it (its three BIO programs, which ran on the board, are below
 * unchanged): core 0 the syncs, core 1 the pixels, core 2 feeding the
 * frame from SRAM by BIO DMA. One byte a pixel, RRGGBB in bits 5:0.
 * Sync on PB4 and PB5, colour on PC7 to PC12.
 *
 * The SDK example puts every pin change on the pixel core's quantum
 * (snap output). Snap applies to every BIO pin, the USB sockets too, and
 * would move each full speed USB edge onto a 40 ns grid, so it is only
 * used when BAO1X_VGA_SNAP is set; the USB host config leaves it off.
 *
 * The console is /dev/console: what is written goes to the screen (80 by
 * 30 characters of the X11 misc fixed 8x13 font from NuttX's nxfonts, in
 * 8 by 16 cells) and to UART2 (/dev/ttyS0), and what is read comes from
 * UART2 and from a USB keyboard on any socket (/dev/kbda). Enough of the
 * VT100 escapes for the NSH line editor are understood. A USB mouse
 * (/dev/mouse0) moves an arrow over the screen.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include <errno.h>
#include <stdio.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>

#include <nuttx/arch.h>
#include <nuttx/fs/fs.h>
#include <nuttx/kmalloc.h>
#include <nuttx/kthread.h>
#include <nuttx/mutex.h>
#include <nuttx/semaphore.h>
#include <nuttx/signal.h>
#include <nuttx/input/mouse.h>

#include "hardware/bio.h"
#include "bao1x_vga.h"

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

#define VGA_W           640
#define VGA_H           480
#define VGA_BYTES       (VGA_W * VGA_H)
#define VGA_DIV         28u
#define VGA_WINDOW      0u
#define PAGE            4096u

#define SYNC_CORE       0u
#define PIXEL_CORE      1u
#define FEED_CORE       2u

#define PIN_HSYNC       4u
#define PIN_VSYNC       5u
#define PIN_COLOUR0     23u             /* PC7 */
#define COLOUR_PINS     6u

#define IOX_DRVSELC     (*(volatile uint32_t *)(0x5012f000u + 0x268u))
#define DRV_12MA        3u

#define CELL_W          8
#define CELL_H          16
#define FONT_H          13
#define COLS            (VGA_W / CELL_W)
#define ROWS            (VGA_H / CELL_H)

#define FG              0x2a            /* light grey */
#define FG_BRIGHT       0x3f
#define BG              0x00
#define CURSOR          0x3c            /* yellow */

#define RXSIZE          256
#define NREADERS        3               /* keyboards and mice read at once */

/****************************************************************************
 * Private Types
 ****************************************************************************/

struct vga_s
{
  FAR uint8_t *alloc;
  FAR uint8_t *fb;              /* page aligned scanout, 640x480 bytes */
  bool running;

  /* text, kept in cells so the terminal can be moved, hidden and shown */

  mutex_t lock;
  uint8_t cch[ROWS][COLS];
  uint8_t cfg[ROWS][COLS];
  int tx, ty;                   /* terminal window origin in pixels */
  int tcols, trows;
  bool tvis;
  int col, row;
  bool cursor_on, cursor_drawn;
  uint8_t fg;
  int esc;                      /* 0 none, 1 after ESC, 2 in CSI */
  int par[4], npar;
  bool priv_mode;

  /* mouse arrow */

  int mx, my;
  int mbuttons;
  bool mouse_drawn;
  bool arrow_off;
  uint8_t under[12][8];

  /* hooks for a desktop: keys (ASCII, or 0x100 plus a HID usage for keys
   * with no ASCII) and mouse reports
   */

  FAR int (*key_hook)(int key);
  FAR void (*mouse_hook)(int x, int y, int buttons);

  /* raw key events for games: HID usage, bit 8 set on press */

  uint16_t kev[32];
  volatile int khead, ktail;
  uint8_t lastrpt[8];

  /* console */

  struct file uart;
  bool uart_open;
  uint8_t rx[RXSIZE];
  volatile int rhead, rtail;
  sem_t rxsem;
  int rxwait;
  FAR struct pollfd *fds[2];
  bool threads;
};

/****************************************************************************
 * Private Data
 ****************************************************************************/

static const uint32_t vga_sync_code[] = {
    0x00300193,  /* 000: addi x3,x0,3 */
    0x00419193,  /* 004: slli x3,x3,0x4 */
    0x00100513,  /* 008: addi x10,x0,1 */
    0x00451513,  /* 00C: slli x10,x10,0x4 */
    0x00018D13,  /* 010: addi x26,x3,0 */
    0x00018A93,  /* 014: addi x21,x3,0 */
    0x00018C13,  /* 018: addi x24,x3,0 */
    0x1E000613,  /* 01C: addi x12,x0,480 */
    0x1EA00693,  /* 020: addi x13,x0,490 */
    0x1EC00713,  /* 024: addi x14,x0,492 */
    0x20D00793,  /* 028: addi x15,x0,525 */
    0x1E000313,  /* 02C: addi x6,x0,480 */
    0x00000493,  /* 030: addi x9,x0,0 */
    0x00000A13,  /* 034: addi x20,x0,0 */
    0x00048E13,  /* 038: addi x28,x9,0 */
    0x28D00293,  /* 03C: addi x5,x0,653 */
    0x00000A13,  /* 040: addi x20,x0,0 */
    0x40D30233,  /* 044: sub x4,x6,x13 */
    0x00123213,  /* 048: sltiu x4,x4,1 */
    0x00521213,  /* 04C: slli x4,x4,0x5 */
    0x00000A13,  /* 050: addi x20,x0,0 */
    0x0041CBB3,  /* 054: xor x23,x3,x4 */
    0x00000A13,  /* 058: addi x20,x0,0 */
    0x40E30233,  /* 05C: sub x4,x6,x14 */
    0x00123213,  /* 060: sltiu x4,x4,1 */
    0x00521B13,  /* 064: slli x22,x4,0x5 */
    0x00000A13,  /* 068: addi x20,x0,0 */
    0xFFF28293,  /* 06C: addi x5,x5,-1 */
    0xFE029CE3,  /* 070: bne x5,x0,68 <l1> */
    0x00000A13,  /* 074: addi x20,x0,0 */
    0x02000B93,  /* 078: addi x23,x0,32 */
    0x05F00293,  /* 07C: addi x5,x0,95 */
    0x00000A13,  /* 080: addi x20,x0,0 */
    0xFFF28293,  /* 084: addi x5,x5,-1 */
    0xFE029CE3,  /* 088: bne x5,x0,80 <l2> */
    0x00000A13,  /* 08C: addi x20,x0,0 */
    0x00050B13,  /* 090: addi x22,x10,0 */
    0x02B00293,  /* 094: addi x5,x0,43 */
    0x00000A13,  /* 098: addi x20,x0,0 */
    0xFFF28293,  /* 09C: addi x5,x5,-1 */
    0xFE029CE3,  /* 0A0: bne x5,x0,98 <l3> */
    0x00000A13,  /* 0A4: addi x20,x0,0 */
    0x00130313,  /* 0A8: addi x6,x6,1 */
    0x00000A13,  /* 0AC: addi x20,x0,0 */
    0x00F31463,  /* 0B0: bne x6,x15,b8 <keep> */
    0x00000313,  /* 0B4: addi x6,x0,0 */
    0x00000A13,  /* 0B8: addi x20,x0,0 */
    0x00C334B3,  /* 0BC: sltu x9,x6,x12 */
    0xF75FF06F,  /* 0C0: jal x0,34 <line> */
};

static const uint32_t vga_pixel_code[] = {
    0x1F800D37,  /* 000: lui x26,0x1f800 */
    0x000D0C13,  /* 004: addi x24,x26,0 # 1f800000 <word+0x1f7fffe0> */
    0x00000A93,  /* 008: addi x21,x0,0 */
    0x00100D93,  /* 00C: addi x27,x0,1 */
    0x0A000493,  /* 010: addi x9,x0,160 */
    0x00048393,  /* 014: addi x7,x9,0 */
    0x000F0293,  /* 018: addi x5,x30,0 */
    0x00100E93,  /* 01C: addi x29,x0,1 */
    0x00088513,  /* 020: addi x10,x17,0 */
    0x00000A13,  /* 024: addi x20,x0,0 */
    0x01751A93,  /* 028: slli x21,x10,0x17 */
    0x00000A13,  /* 02C: addi x20,x0,0 */
    0x00F51A93,  /* 030: slli x21,x10,0xf */
    0xFFF38393,  /* 034: addi x7,x7,-1 */
    0x00000A13,  /* 038: addi x20,x0,0 */
    0x00751A93,  /* 03C: slli x21,x10,0x7 */
    0x00000A13,  /* 040: addi x20,x0,0 */
    0x00155A93,  /* 044: srli x21,x10,0x1 */
    0xFC039CE3,  /* 048: bne x7,x0,20 <word> */
    0x00000A13,  /* 04C: addi x20,x0,0 */
    0x00000A93,  /* 050: addi x21,x0,0 */
    0x00048393,  /* 054: addi x7,x9,0 */
    0xFC1FF06F,  /* 058: jal x0,18 <line> */
};

static const uint32_t vga_feed_code[] = {
    0x00090413,  /* 000: addi x8,x18,0 */
    0x00090493,  /* 004: addi x9,x18,0 */
    0x00040513,  /* 008: addi x10,x8,0 */
    0x00052583,  /* 00C: lw x11,0(x10) */
    0x00058893,  /* 010: addi x17,x11,0 */
    0x00450513,  /* 014: addi x10,x10,4 */
    0xFE951AE3,  /* 018: bne x10,x9,c <loop> */
    0xFEDFF06F,  /* 01C: jal x0,8 <frame> */
};

/* X11 misc fixed 8x13, characters 32 to 126 (from NuttX's
 * libs/libnx/nxfonts/nxfonts_x11-misc-fixed-8x13.h)
 */

static const uint8_t g_font[95][FONT_H] =
{
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* ' ' */
  { 0x00, 0x00, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x10, 0x00, 0x00 }, /* '!' */
  { 0x00, 0x00, 0x24, 0x24, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* '"' */
  { 0x00, 0x00, 0x00, 0x24, 0x24, 0x7e, 0x24, 0x7e, 0x24, 0x24, 0x00, 0x00, 0x00 }, /* '#' */
  { 0x00, 0x00, 0x10, 0x3c, 0x50, 0x50, 0x38, 0x14, 0x14, 0x78, 0x10, 0x00, 0x00 }, /* '$' */
  { 0x00, 0x00, 0x22, 0x52, 0x24, 0x08, 0x08, 0x10, 0x24, 0x2a, 0x44, 0x00, 0x00 }, /* '%' */
  { 0x00, 0x00, 0x00, 0x00, 0x30, 0x48, 0x48, 0x30, 0x4a, 0x44, 0x3a, 0x00, 0x00 }, /* '&' */
  { 0x00, 0x00, 0x10, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* "'" */
  { 0x00, 0x00, 0x04, 0x08, 0x08, 0x10, 0x10, 0x10, 0x08, 0x08, 0x04, 0x00, 0x00 }, /* '(' */
  { 0x00, 0x00, 0x20, 0x10, 0x10, 0x08, 0x08, 0x08, 0x10, 0x10, 0x20, 0x00, 0x00 }, /* ')' */
  { 0x00, 0x00, 0x24, 0x18, 0x7e, 0x18, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* '*' */
  { 0x00, 0x00, 0x00, 0x00, 0x10, 0x10, 0x7c, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00 }, /* '+' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x38, 0x30, 0x40, 0x00 }, /* ',' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* '-' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x38, 0x10, 0x00 }, /* '.' */
  { 0x00, 0x00, 0x02, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x80, 0x00, 0x00 }, /* '/' */
  { 0x00, 0x00, 0x18, 0x24, 0x42, 0x42, 0x42, 0x42, 0x42, 0x24, 0x18, 0x00, 0x00 }, /* '0' */
  { 0x00, 0x00, 0x10, 0x30, 0x50, 0x10, 0x10, 0x10, 0x10, 0x10, 0x7c, 0x00, 0x00 }, /* '1' */
  { 0x00, 0x00, 0x3c, 0x42, 0x42, 0x02, 0x04, 0x18, 0x20, 0x40, 0x7e, 0x00, 0x00 }, /* '2' */
  { 0x00, 0x00, 0x7e, 0x02, 0x04, 0x08, 0x1c, 0x02, 0x02, 0x42, 0x3c, 0x00, 0x00 }, /* '3' */
  { 0x00, 0x00, 0x04, 0x0c, 0x14, 0x24, 0x44, 0x44, 0x7e, 0x04, 0x04, 0x00, 0x00 }, /* '4' */
  { 0x00, 0x00, 0x7e, 0x40, 0x40, 0x5c, 0x62, 0x02, 0x02, 0x42, 0x3c, 0x00, 0x00 }, /* '5' */
  { 0x00, 0x00, 0x1c, 0x20, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x3c, 0x00, 0x00 }, /* '6' */
  { 0x00, 0x00, 0x7e, 0x02, 0x04, 0x08, 0x08, 0x10, 0x10, 0x20, 0x20, 0x00, 0x00 }, /* '7' */
  { 0x00, 0x00, 0x3c, 0x42, 0x42, 0x42, 0x3c, 0x42, 0x42, 0x42, 0x3c, 0x00, 0x00 }, /* '8' */
  { 0x00, 0x00, 0x3c, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x02, 0x04, 0x38, 0x00, 0x00 }, /* '9' */
  { 0x00, 0x00, 0x00, 0x00, 0x10, 0x38, 0x10, 0x00, 0x00, 0x10, 0x38, 0x10, 0x00 }, /* ':' */
  { 0x00, 0x00, 0x00, 0x00, 0x10, 0x38, 0x10, 0x00, 0x00, 0x38, 0x30, 0x40, 0x00 }, /* ';' */
  { 0x00, 0x00, 0x02, 0x04, 0x08, 0x10, 0x20, 0x10, 0x08, 0x04, 0x02, 0x00, 0x00 }, /* '<' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x7e, 0x00, 0x00, 0x7e, 0x00, 0x00, 0x00, 0x00 }, /* '=' */
  { 0x00, 0x00, 0x40, 0x20, 0x10, 0x08, 0x04, 0x08, 0x10, 0x20, 0x40, 0x00, 0x00 }, /* '>' */
  { 0x00, 0x00, 0x3c, 0x42, 0x42, 0x02, 0x04, 0x08, 0x08, 0x00, 0x08, 0x00, 0x00 }, /* '?' */
  { 0x00, 0x00, 0x3c, 0x42, 0x42, 0x4e, 0x52, 0x56, 0x4a, 0x40, 0x3c, 0x00, 0x00 }, /* '@' */
  { 0x00, 0x00, 0x18, 0x24, 0x42, 0x42, 0x42, 0x7e, 0x42, 0x42, 0x42, 0x00, 0x00 }, /* 'A' */
  { 0x00, 0x00, 0x78, 0x44, 0x42, 0x44, 0x78, 0x44, 0x42, 0x44, 0x78, 0x00, 0x00 }, /* 'B' */
  { 0x00, 0x00, 0x3c, 0x42, 0x40, 0x40, 0x40, 0x40, 0x40, 0x42, 0x3c, 0x00, 0x00 }, /* 'C' */
  { 0x00, 0x00, 0x78, 0x44, 0x42, 0x42, 0x42, 0x42, 0x42, 0x44, 0x78, 0x00, 0x00 }, /* 'D' */
  { 0x00, 0x00, 0x7e, 0x40, 0x40, 0x40, 0x78, 0x40, 0x40, 0x40, 0x7e, 0x00, 0x00 }, /* 'E' */
  { 0x00, 0x00, 0x7e, 0x40, 0x40, 0x40, 0x78, 0x40, 0x40, 0x40, 0x40, 0x00, 0x00 }, /* 'F' */
  { 0x00, 0x00, 0x3c, 0x42, 0x40, 0x40, 0x40, 0x4e, 0x42, 0x46, 0x3a, 0x00, 0x00 }, /* 'G' */
  { 0x00, 0x00, 0x42, 0x42, 0x42, 0x42, 0x7e, 0x42, 0x42, 0x42, 0x42, 0x00, 0x00 }, /* 'H' */
  { 0x00, 0x00, 0x7c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x7c, 0x00, 0x00 }, /* 'I' */
  { 0x00, 0x00, 0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x44, 0x38, 0x00, 0x00 }, /* 'J' */
  { 0x00, 0x00, 0x42, 0x44, 0x48, 0x50, 0x60, 0x50, 0x48, 0x44, 0x42, 0x00, 0x00 }, /* 'K' */
  { 0x00, 0x00, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7e, 0x00, 0x00 }, /* 'L' */
  { 0x00, 0x00, 0x82, 0x82, 0xc6, 0xaa, 0x92, 0x92, 0x82, 0x82, 0x82, 0x00, 0x00 }, /* 'M' */
  { 0x00, 0x00, 0x42, 0x42, 0x62, 0x52, 0x4a, 0x46, 0x42, 0x42, 0x42, 0x00, 0x00 }, /* 'N' */
  { 0x00, 0x00, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c, 0x00, 0x00 }, /* 'O' */
  { 0x00, 0x00, 0x7c, 0x42, 0x42, 0x42, 0x7c, 0x40, 0x40, 0x40, 0x40, 0x00, 0x00 }, /* 'P' */
  { 0x00, 0x00, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x52, 0x4a, 0x3c, 0x02, 0x00 }, /* 'Q' */
  { 0x00, 0x00, 0x7c, 0x42, 0x42, 0x42, 0x7c, 0x50, 0x48, 0x44, 0x42, 0x00, 0x00 }, /* 'R' */
  { 0x00, 0x00, 0x3c, 0x42, 0x40, 0x40, 0x3c, 0x02, 0x02, 0x42, 0x3c, 0x00, 0x00 }, /* 'S' */
  { 0x00, 0x00, 0xfe, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x00 }, /* 'T' */
  { 0x00, 0x00, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c, 0x00, 0x00 }, /* 'U' */
  { 0x00, 0x00, 0x82, 0x82, 0x44, 0x44, 0x44, 0x28, 0x28, 0x28, 0x10, 0x00, 0x00 }, /* 'V' */
  { 0x00, 0x00, 0x82, 0x82, 0x82, 0x82, 0x92, 0x92, 0x92, 0xaa, 0x44, 0x00, 0x00 }, /* 'W' */
  { 0x00, 0x00, 0x82, 0x82, 0x44, 0x28, 0x10, 0x28, 0x44, 0x82, 0x82, 0x00, 0x00 }, /* 'X' */
  { 0x00, 0x00, 0x82, 0x82, 0x44, 0x28, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x00 }, /* 'Y' */
  { 0x00, 0x00, 0x7e, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x40, 0x7e, 0x00, 0x00 }, /* 'Z' */
  { 0x00, 0x00, 0x3c, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x3c, 0x00, 0x00 }, /* '[' */
  { 0x00, 0x00, 0x80, 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x02, 0x00, 0x00 }, /* '\\' */
  { 0x00, 0x00, 0x78, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x78, 0x00, 0x00 }, /* ']' */
  { 0x00, 0x00, 0x10, 0x28, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* '^' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xfe, 0x00 }, /* '_' */
  { 0x00, 0x10, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* '`' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3c, 0x02, 0x3e, 0x42, 0x46, 0x3a, 0x00, 0x00 }, /* 'a' */
  { 0x00, 0x00, 0x40, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x62, 0x5c, 0x00, 0x00 }, /* 'b' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3c, 0x42, 0x40, 0x40, 0x42, 0x3c, 0x00, 0x00 }, /* 'c' */
  { 0x00, 0x00, 0x02, 0x02, 0x02, 0x3a, 0x46, 0x42, 0x42, 0x46, 0x3a, 0x00, 0x00 }, /* 'd' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3c, 0x42, 0x7e, 0x40, 0x42, 0x3c, 0x00, 0x00 }, /* 'e' */
  { 0x00, 0x00, 0x1c, 0x22, 0x20, 0x20, 0x7c, 0x20, 0x20, 0x20, 0x20, 0x00, 0x00 }, /* 'f' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3a, 0x44, 0x44, 0x38, 0x40, 0x3c, 0x42, 0x3c }, /* 'g' */
  { 0x00, 0x00, 0x40, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x42, 0x00, 0x00 }, /* 'h' */
  { 0x00, 0x00, 0x00, 0x10, 0x00, 0x30, 0x10, 0x10, 0x10, 0x10, 0x7c, 0x00, 0x00 }, /* 'i' */
  { 0x00, 0x00, 0x00, 0x04, 0x00, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x44, 0x44, 0x38 }, /* 'j' */
  { 0x00, 0x00, 0x40, 0x40, 0x40, 0x44, 0x48, 0x70, 0x48, 0x44, 0x42, 0x00, 0x00 }, /* 'k' */
  { 0x00, 0x00, 0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x7c, 0x00, 0x00 }, /* 'l' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0xec, 0x92, 0x92, 0x92, 0x92, 0x82, 0x00, 0x00 }, /* 'm' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x42, 0x00, 0x00 }, /* 'n' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x3c, 0x00, 0x00 }, /* 'o' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x5c, 0x62, 0x42, 0x62, 0x5c, 0x40, 0x40, 0x40 }, /* 'p' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3a, 0x46, 0x42, 0x46, 0x3a, 0x02, 0x02, 0x02 }, /* 'q' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x5c, 0x22, 0x20, 0x20, 0x20, 0x20, 0x00, 0x00 }, /* 'r' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3c, 0x42, 0x30, 0x0c, 0x42, 0x3c, 0x00, 0x00 }, /* 's' */
  { 0x00, 0x00, 0x00, 0x20, 0x20, 0x7c, 0x20, 0x20, 0x20, 0x22, 0x1c, 0x00, 0x00 }, /* 't' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x44, 0x44, 0x44, 0x44, 0x44, 0x3a, 0x00, 0x00 }, /* 'u' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x44, 0x44, 0x44, 0x28, 0x28, 0x10, 0x00, 0x00 }, /* 'v' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x82, 0x82, 0x92, 0x92, 0xaa, 0x44, 0x00, 0x00 }, /* 'w' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x00, 0x00 }, /* 'x' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x42, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x42, 0x3c }, /* 'y' */
  { 0x00, 0x00, 0x00, 0x00, 0x00, 0x7e, 0x04, 0x08, 0x10, 0x20, 0x7e, 0x00, 0x00 }, /* 'z' */
  { 0x00, 0x00, 0x0e, 0x10, 0x10, 0x08, 0x30, 0x08, 0x10, 0x10, 0x0e, 0x00, 0x00 }, /* '{' */
  { 0x00, 0x00, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x00 }, /* '|' */
  { 0x00, 0x00, 0x70, 0x08, 0x08, 0x10, 0x0c, 0x10, 0x08, 0x08, 0x70, 0x00, 0x00 }, /* '}' */
  { 0x00, 0x00, 0x24, 0x54, 0x48, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* '~' */
};

/* 12 rows of the mouse arrow: 1 outline, 2 fill */

static const char *const g_arrow[12] =
{
  "1       ",
  "11      ",
  "121     ",
  "1221    ",
  "12221   ",
  "122221  ",
  "1222221 ",
  "12222221",
  "1222111 ",
  "121121  ",
  "11  121 ",
  "     11 ",
};

static struct vga_s g_vga;

/* The frame's address, for the emulator's --fb-shot */

FAR uint8_t *g_bao1x_fb;

static void    vgacon_out(FAR const char *buffer, size_t buflen);
static int     vgacon_open(FAR struct file *filep);
static int     vgacon_close(FAR struct file *filep);
static ssize_t vgacon_read(FAR struct file *filep, FAR char *buffer,
                           size_t buflen);
static ssize_t vgacon_write(FAR struct file *filep, FAR const char *buffer,
                            size_t buflen);
static int     vgacon_ioctl(FAR struct file *filep, int cmd,
                            unsigned long arg);
static int     vgacon_poll(FAR struct file *filep, FAR struct pollfd *fds,
                           bool setup);

static const struct file_operations g_vgacon_fops =
{
  vgacon_open,                  /* open */
  vgacon_close,                 /* close */
  vgacon_read,                  /* read */
  vgacon_write,                 /* write */
  NULL,                         /* seek */
  vgacon_ioctl,                 /* ioctl */
  NULL,                         /* mmap */
  NULL,                         /* truncate */
  vgacon_poll                   /* poll */
};

/****************************************************************************
 * Private Functions
 ****************************************************************************/

/* The BIO reads SRAM directly, so what the CPU drew has to leave its data
 * cache. The same sequence as the SDK example.
 */

static void dcache_flush(void)
{
  __asm__ volatile ("fence\n"
                    ".word 0x500F\n"
                    "nop\n"
                    "nop\n"
                    "nop\n"
                    "nop\n"
                    ::: "memory");
}

static void fill(int x, int y, int w, int h, uint8_t c)
{
  int i;

  for (i = 0; i < h; i++)
    {
      memset(g_vga.fb + (y + i) * VGA_W + x, c, w);
    }
}

/* Mouse arrow: drawn over everything, taken away before the text below
 * it changes.
 */

static void mouse_hide(void)
{
  int i;
  int j;

  if (!g_vga.mouse_drawn)
    {
      return;
    }

  for (i = 0; i < 12; i++)
    {
      for (j = 0; j < 8; j++)
        {
          int x = g_vga.mx + j;
          int y = g_vga.my + i;

          if (x < VGA_W && y < VGA_H)
            {
              g_vga.fb[y * VGA_W + x] = g_vga.under[i][j];
            }
        }
    }

  g_vga.mouse_drawn = false;
}

static void mouse_show(void)
{
  int i;
  int j;

  if (g_vga.mouse_drawn || g_vga.mx < 0 || g_vga.arrow_off)
    {
      return;
    }

  for (i = 0; i < 12; i++)
    {
      for (j = 0; j < 8; j++)
        {
          int x = g_vga.mx + j;
          int y = g_vga.my + i;
          char c = g_arrow[i][j];

          if (x >= VGA_W || y >= VGA_H)
            {
              continue;
            }

          g_vga.under[i][j] = g_vga.fb[y * VGA_W + x];
          if (c == '1')
            {
              g_vga.fb[y * VGA_W + x] = 0x00;
            }
          else if (c == '2')
            {
              g_vga.fb[y * VGA_W + x] = 0x3f;
            }
        }
    }

  g_vga.mouse_drawn = true;
}

static void paint_glyph(int x, int y, char ch, uint8_t fg, uint8_t bg)
{
  FAR const uint8_t *glyph;
  FAR uint8_t *p;
  int i;
  int j;

  if ((unsigned char)ch < 32 || (unsigned char)ch > 126)
    {
      ch = ' ';
    }

  glyph = g_font[ch - 32];
  p = g_vga.fb + y * VGA_W + x;
  for (i = 0; i < CELL_H; i++, p += VGA_W)
    {
      int r = i - 1;
      uint8_t bits = (r >= 0 && r < FONT_H) ? glyph[r] : 0;

      for (j = 0; j < CELL_W; j++)
        {
          p[j] = (bits & (0x80 >> j)) ? fg : bg;
        }
    }
}

static void draw_char(int col, int row, char ch, uint8_t fg, uint8_t bg)
{
  g_vga.cch[row][col] = (uint8_t)ch;
  g_vga.cfg[row][col] = fg;
  if (g_vga.tvis)
    {
      paint_glyph(g_vga.tx + col * CELL_W, g_vga.ty + row * CELL_H, ch,
                  fg, bg);
    }
}

static void term_fill(int col, int row, int cols, int rows)
{
  int r;

  for (r = row; r < row + rows; r++)
    {
      memset(&g_vga.cch[r][col], ' ', cols);
      memset(&g_vga.cfg[r][col], FG, cols);
    }

  if (g_vga.tvis)
    {
      fill(g_vga.tx + col * CELL_W, g_vga.ty + row * CELL_H,
           cols * CELL_W, rows * CELL_H, BG);
    }
}

static void term_repaint(void)
{
  int r;
  int c;

  if (!g_vga.tvis)
    {
      return;
    }

  for (r = 0; r < g_vga.trows; r++)
    {
      for (c = 0; c < g_vga.tcols; c++)
        {
          paint_glyph(g_vga.tx + c * CELL_W, g_vga.ty + r * CELL_H,
                      (char)g_vga.cch[r][c], g_vga.cfg[r][c], BG);
        }
    }
}

static void cursor(bool show)
{
  FAR uint8_t *p;
  int j;

  if (!g_vga.tvis)
    {
      g_vga.cursor_drawn = false;
      return;
    }

  if (show == g_vga.cursor_drawn || g_vga.col >= g_vga.tcols)
    {
      return;
    }

  p = g_vga.fb + (g_vga.ty + g_vga.row * CELL_H + CELL_H - 2) * VGA_W +
      g_vga.tx + g_vga.col * CELL_W;
  for (j = 0; j < CELL_W; j++)
    {
      p[j] ^= CURSOR;
      p[j + VGA_W] ^= CURSOR;
    }

  g_vga.cursor_drawn = show;
}

static void scroll(void)
{
  int y;

  memmove(&g_vga.cch[0][0], &g_vga.cch[1][0], (ROWS - 1) * COLS);
  memmove(&g_vga.cfg[0][0], &g_vga.cfg[1][0], (ROWS - 1) * COLS);
  if (g_vga.tvis)
    {
      for (y = 0; y < (g_vga.trows - 1) * CELL_H; y++)
        {
          memmove(g_vga.fb + (g_vga.ty + y) * VGA_W + g_vga.tx,
                  g_vga.fb + (g_vga.ty + y + CELL_H) * VGA_W + g_vga.tx,
                  g_vga.tcols * CELL_W);
        }
    }

  term_fill(0, g_vga.trows - 1, g_vga.tcols, 1);
}

static void newline(void)
{
  g_vga.col = 0;
  if (++g_vga.row >= g_vga.trows)
    {
      g_vga.row = g_vga.trows - 1;
      scroll();
    }
}

static void erase_line(int mode)
{
  int from = mode == 0 ? g_vga.col : 0;
  int to = mode == 1 ? g_vga.col + 1 : g_vga.tcols;

  if (to > g_vga.tcols)
    {
      to = g_vga.tcols;
    }

  if (from < g_vga.tcols && to > from)
    {
      term_fill(from, g_vga.row, to - from, 1);
    }
}

static void csi(char final)
{
  int n = g_vga.npar > 0 && g_vga.par[0] > 0 ? g_vga.par[0] : 1;

  switch (final)
    {
      case 'A':
        g_vga.row = g_vga.row - n < 0 ? 0 : g_vga.row - n;
        break;

      case 'B':
        g_vga.row = g_vga.row + n >= g_vga.trows ? g_vga.trows - 1 : g_vga.row + n;
        break;

      case 'C':
        g_vga.col = g_vga.col + n >= g_vga.tcols ? g_vga.tcols - 1 : g_vga.col + n;
        break;

      case 'D':
        g_vga.col = g_vga.col - n < 0 ? 0 : g_vga.col - n;
        break;

      case 'H':
      case 'f':
        g_vga.row = g_vga.npar > 0 && g_vga.par[0] > 0 ? g_vga.par[0] - 1 : 0;
        g_vga.col = g_vga.npar > 1 && g_vga.par[1] > 0 ? g_vga.par[1] - 1 : 0;
        if (g_vga.row >= g_vga.trows)
          {
            g_vga.row = g_vga.trows - 1;
          }

        if (g_vga.col >= g_vga.tcols)
          {
            g_vga.col = g_vga.tcols - 1;
          }
        break;

      case 'J':
        if (g_vga.npar > 0 && g_vga.par[0] == 2)
          {
            term_fill(0, 0, g_vga.tcols, g_vga.trows);
            g_vga.row = 0;
            g_vga.col = 0;
          }
        else
          {
            erase_line(0);
            if (g_vga.row + 1 < g_vga.trows)
              {
                term_fill(0, g_vga.row + 1, g_vga.tcols,
                          g_vga.trows - g_vga.row - 1);
              }
          }
        break;

      case 'K':
        erase_line(g_vga.npar > 0 ? g_vga.par[0] : 0);
        break;

      case 'm':
        g_vga.fg = (g_vga.npar > 0 && g_vga.par[0] == 1) ? FG_BRIGHT : FG;
        break;

      case 'h':
      case 'l':
        if (g_vga.priv_mode && g_vga.npar > 0 && g_vga.par[0] == 25)
          {
            g_vga.cursor_on = final == 'h';
          }
        break;

      default:
        break;
    }
}

static void put(char ch)
{
  if (g_vga.esc == 1)
    {
      g_vga.esc = ch == '[' ? 2 : 0;
      g_vga.npar = 0;
      g_vga.par[0] = 0;
      g_vga.priv_mode = false;
      return;
    }

  if (g_vga.esc == 2)
    {
      if (ch == '?')
        {
          g_vga.priv_mode = true;
        }
      else if (ch >= '0' && ch <= '9')
        {
          if (g_vga.npar == 0)
            {
              g_vga.npar = 1;
              g_vga.par[0] = 0;
            }

          g_vga.par[g_vga.npar - 1] = g_vga.par[g_vga.npar - 1] * 10 +
                                      (ch - '0');
        }
      else if (ch == ';')
        {
          if (g_vga.npar < 4)
            {
              g_vga.par[g_vga.npar++] = 0;
            }
        }
      else
        {
          csi(ch);
          g_vga.esc = 0;
        }

      return;
    }

  switch (ch)
    {
      case '\033':
        g_vga.esc = 1;
        break;

      case '\n':
        newline();
        break;

      case '\r':
        g_vga.col = 0;
        break;

      case '\b':
        if (g_vga.col > 0)
          {
            g_vga.col--;
          }
        break;

      case '\t':
        g_vga.col = (g_vga.col + 8) & ~7;
        if (g_vga.col >= g_vga.tcols)
          {
            newline();
          }
        break;

      case '\a':
        break;

      default:
        if ((unsigned char)ch < 32)
          {
            break;
          }

        if (g_vga.col >= g_vga.tcols)
          {
            newline();
          }

        draw_char(g_vga.col, g_vga.row, ch, g_vga.fg, BG);
        g_vga.col++;
        break;
    }
}

static void vga_text(FAR const char *buf, size_t len)
{
  size_t i;

  if (!g_vga.running)
    {
      return;
    }

  nxmutex_lock(&g_vga.lock);
  mouse_hide();
  cursor(false);
  for (i = 0; i < len; i++)
    {
      put(buf[i]);
    }

  if (g_vga.cursor_on)
    {
      cursor(true);
    }

  mouse_show();
  dcache_flush();
  nxmutex_unlock(&g_vga.lock);
}

/* Console input: bytes from UART2 and the keyboard meet here */

static void rx_put(FAR const char *buf, int n);

/* Keys go to the desktop's hook first (when there is one); what it does
 * not take goes to the console.
 */

static void rx_push(FAR const char *buf, int n)
{
  FAR int (*hook)(int key) = g_vga.key_hook;
  int i;
  int k = 0;
  char out[32];

  if (hook == NULL)
    {
      rx_put(buf, n);
      return;
    }

  for (i = 0; i < n; i++)
    {
      if (hook((unsigned char)buf[i]) == 0)
        {
          out[k++] = buf[i];
          if (k == sizeof(out))
            {
              rx_put(out, k);
              k = 0;
            }
        }
    }

  if (k > 0)
    {
      rx_put(out, k);
    }
}

static void rx_put(FAR const char *buf, int n)
{
  irqstate_t flags;
  int i;

  flags = enter_critical_section();
  for (i = 0; i < n; i++)
    {
      int next = (g_vga.rhead + 1) % RXSIZE;

      if (next == g_vga.rtail)
        {
          break;
        }

      g_vga.rx[g_vga.rhead] = (uint8_t)buf[i];
      g_vga.rhead = next;
    }

  while (g_vga.rxwait > 0)
    {
      g_vga.rxwait--;
      nxsem_post(&g_vga.rxsem);
    }

  for (i = 0; i < 2; i++)
    {
      if (g_vga.fds[i] != NULL)
        {
          poll_notify(&g_vga.fds[i], 1, POLLIN);
        }
    }

  leave_critical_section(flags);
}

/* UART2 is not a console device here, so its line handling is done here:
 * a terminal's CR (or CR LF) is a newline.
 */

static int uart_reader(int argc, FAR char *argv[])
{
  char buf[32];
  bool cr = false;

  for (; ; )
    {
      ssize_t n = g_vga.uart_open ?
                  file_read(&g_vga.uart, buf, sizeof(buf)) : -EBADF;

      if (n > 0)
        {
          int i;
          int k = 0;

          for (i = 0; i < n; i++)
            {
              char ch = buf[i];

              if (ch == '\n' && cr)
                {
                  cr = false;
                  continue;
                }

              cr = ch == '\r';
              buf[k++] = cr ? '\n' : ch;
            }

          rx_push(buf, k);
        }
      else
        {
          nxsig_usleep(100000);
        }
    }

  return 0;
}

/* One reader for each keyboard there can be (/dev/kbda, kbdb, kbdc),
 * so a keyboard types into the console on whichever socket it is.
 */

static int kbd_reader(int argc, FAR char *argv[])
{
  struct file kbd;
  char path[16];
  char buf[32];

  snprintf(path, sizeof(path), "/dev/kbd%s", argc > 1 ? argv[1] : "a");
  for (; ; )
    {
      if (file_open(&kbd, path, O_RDONLY) < 0)
        {
          nxsig_usleep(500000);
          continue;
        }

      for (; ; )
        {
          ssize_t n = file_read(&kbd, buf, sizeof(buf));

          if (n <= 0)
            {
              break;
            }

          rx_push(buf, (int)n);
        }

      file_close(&kbd);
      nxsig_usleep(500000);
    }

  return 0;
}

#ifdef CONFIG_USBHOST_HIDMOUSE
static int mouse_reader(int argc, FAR char *argv[])
{
  struct file mouse;
  struct mouse_report_s rpt;
  char path[16];

  snprintf(path, sizeof(path), "/dev/mouse%s", argc > 1 ? argv[1] : "0");
  for (; ; )
    {
      if (file_open(&mouse, path, O_RDONLY) < 0)
        {
          nxsig_usleep(500000);
          continue;
        }

      for (; ; )
        {
          ssize_t n = file_read(&mouse, &rpt, sizeof(rpt));
          int x;
          int y;

          if (n < (ssize_t)sizeof(rpt))
            {
              break;
            }

          x = rpt.x;
          y = rpt.y;
          g_vga.mbuttons = rpt.buttons;
          if (x < 0)
            {
              x = 0;
            }

          if (y < 0)
            {
              y = 0;
            }

          if (x > VGA_W - 1)
            {
              x = VGA_W - 1;
            }

          if (y > VGA_H - 1)
            {
              y = VGA_H - 1;
            }

          if (!g_vga.running)
            {
              continue;
            }

          nxmutex_lock(&g_vga.lock);
          mouse_hide();
          g_vga.mx = x;
          g_vga.my = y;
          mouse_show();
          dcache_flush();
          nxmutex_unlock(&g_vga.lock);
          if (g_vga.mouse_hook != NULL)
            {
              g_vga.mouse_hook(x, y, rpt.buttons);
            }
        }

      file_close(&mouse);
      if (g_vga.running)
        {
          nxmutex_lock(&g_vga.lock);
          mouse_hide();
          g_vga.mx = -1;
          dcache_flush();
          nxmutex_unlock(&g_vga.lock);
        }

      nxsig_usleep(500000);
    }

  return 0;
}
#endif

static void start_threads(void)
{
  int i;

  if (g_vga.threads)
    {
      return;
    }

  g_vga.threads = true;
  kthread_create("conuart", 100, 1024, uart_reader, NULL);
  for (i = 0; i < NREADERS; i++)
    {
      static const char *const kbd[NREADERS] =
      {
        "a", "b", "c"
      };

      FAR char *argv[2];

      argv[0] = (FAR char *)kbd[i];
      argv[1] = NULL;
      kthread_create("conkbd", 100, 1536, kbd_reader, argv);
    }

#ifdef CONFIG_USBHOST_HIDMOUSE
  for (i = 0; i < NREADERS; i++)
    {
      static const char *const mouse[NREADERS] =
      {
        "0", "1", "2"
      };

      FAR char *argv[2];

      argv[0] = (FAR char *)mouse[i];
      argv[1] = NULL;
      kthread_create("conmouse", 100, 1536, mouse_reader, argv);
    }
#endif
}

static void uart_attach(void)
{
  if (!g_vga.uart_open &&
      file_open(&g_vga.uart, "/dev/ttyS0", O_RDWR) >= 0)
    {
      g_vga.uart_open = true;
    }
}

/****************************************************************************
 * Console operations
 ****************************************************************************/

static int vgacon_open(FAR struct file *filep)
{
  return OK;
}

static int vgacon_close(FAR struct file *filep)
{
  return OK;
}

static void vgacon_echo(FAR const char *buffer, size_t n)
{
  static int escape;
  char out[32];
  size_t i;
  size_t k = 0;

  for (i = 0; i < n; i++)
    {
      char ch = buffer[i];

      if (ch == '\033')
        {
          escape = 2;
          continue;
        }

      if (escape > 0)
        {
          escape--;
          continue;
        }

      if ((unsigned char)ch >= 32 && ch != 127)
        {
          out[k++] = ch;
        }
      else if (ch == '\n')
        {
          out[k++] = ch;
        }

      if (k == sizeof(out))
        {
          vgacon_out(out, k);
          k = 0;
        }
    }

  if (k > 0)
    {
      vgacon_out(out, k);
    }
}

static ssize_t vgacon_read(FAR struct file *filep, FAR char *buffer,
                           size_t buflen)
{
  irqstate_t flags;
  size_t n = 0;

  uart_attach();
  start_threads();

  flags = enter_critical_section();
  while (g_vga.rhead == g_vga.rtail)
    {
      int ret;

      if (filep->f_oflags & O_NONBLOCK)
        {
          leave_critical_section(flags);
          return -EAGAIN;
        }

      g_vga.rxwait++;
      ret = nxsem_wait(&g_vga.rxsem);
      if (ret < 0)
        {
          leave_critical_section(flags);
          return ret;
        }
    }

  while (n < buflen && g_vga.rhead != g_vga.rtail)
    {
      buffer[n++] = (char)g_vga.rx[g_vga.rtail];
      g_vga.rtail = (g_vga.rtail + 1) % RXSIZE;
    }

  leave_critical_section(flags);

  vgacon_echo(buffer, n);
  return (ssize_t)n;
}

/* Out to UART2, with each newline sent as CR LF, and to the screen */

static void vgacon_out(FAR const char *buffer, size_t buflen)
{
  size_t i;
  size_t from = 0;

  uart_attach();
  for (i = 0; i <= buflen; i++)
    {
      if (i < buflen && buffer[i] != '\n')
        {
          continue;
        }

      if (g_vga.uart_open)
        {
          if (i > from)
            {
              file_write(&g_vga.uart, buffer + from, i - from);
            }

          if (i < buflen)
            {
              file_write(&g_vga.uart, "\r\n", 2);
            }
        }
      else
        {
          size_t k;

          for (k = from; k < i; k++)
            {
              up_putc(buffer[k]);
            }

          if (i < buflen)
            {
              up_putc('\r');
              up_putc('\n');
            }
        }

      from = i + 1;
    }

  vga_text(buffer, buflen);
}

static ssize_t vgacon_write(FAR struct file *filep, FAR const char *buffer,
                            size_t buflen)
{
  vgacon_out(buffer, buflen);
  return (ssize_t)buflen;
}

static int vgacon_ioctl(FAR struct file *filep, int cmd, unsigned long arg)
{
  if (g_vga.uart_open)
    {
      return file_ioctl(&g_vga.uart, cmd, arg);
    }

  return -ENOTTY;
}

static int vgacon_poll(FAR struct file *filep, FAR struct pollfd *fds,
                       bool setup)
{
  irqstate_t flags = enter_critical_section();
  int i;

  if (setup)
    {
      for (i = 0; i < 2; i++)
        {
          if (g_vga.fds[i] == NULL)
            {
              g_vga.fds[i] = fds;
              fds->priv = &g_vga.fds[i];
              break;
            }
        }

      if (i == 2)
        {
          leave_critical_section(flags);
          return -EBUSY;
        }

      if (g_vga.rhead != g_vga.rtail)
        {
          poll_notify(&fds, 1, POLLIN);
        }

      poll_notify(&fds, 1, POLLOUT);
    }
  else if (fds->priv != NULL)
    {
      *(FAR struct pollfd **)fds->priv = NULL;
      fds->priv = NULL;
    }

  leave_critical_section(flags);
  return OK;
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

extern FAR void (*g_hidkbd_report_hook)(FAR const uint8_t *report);

static void kev_put(uint16_t ev)
{
  int next = (g_vga.khead + 1) % 32;

  if (next != g_vga.ktail)
    {
      g_vga.kev[g_vga.khead] = ev;
      g_vga.khead = next;
    }
}

static bool in_report(FAR const uint8_t *r, uint8_t usage)
{
  int i;

  for (i = 2; i < 8; i++)
    {
      if (r[i] == usage)
        {
          return true;
        }
    }

  return false;
}

static void kbd_report(FAR const uint8_t *r)
{
  static const struct
  {
    uint8_t usage;
    char seq[5];
  }
  vt[] =
  {
    { 0x52, "\033[A" }, { 0x51, "\033[B" }, { 0x4f, "\033[C" },
    { 0x50, "\033[D" }, { 0x4a, "\033[H" }, { 0x4d, "\033[F" },
    { 0x4c, "\033[3~" },
  };

  int i;
  int b;

  /* modifiers as usages 0xe0 to 0xe7, as HID numbers them */

  for (b = 0; b < 8; b++)
    {
      bool now = (r[0] >> b) & 1;
      bool was = (g_vga.lastrpt[0] >> b) & 1;

      if (now != was)
        {
          kev_put((uint16_t)((0xe0 + b) | (now ? 0x100 : 0)));
        }
    }

  for (i = 2; i < 8; i++)
    {
      uint8_t u = g_vga.lastrpt[i];

      if (u > 3 && !in_report(r, u))
        {
          kev_put(u);
        }
    }

  for (i = 2; i < 8; i++)
    {
      uint8_t u = r[i];
      int j;

      if (u <= 3 || in_report(g_vga.lastrpt, u))
        {
          continue;
        }

      kev_put((uint16_t)(u | 0x100));

      /* keys with no ASCII: Escape and Tab come as ASCII already */

      if ((u >= 0x3a && u <= 0x45) || (u >= 0x49 && u <= 0x52))
        {
          if (g_vga.key_hook != NULL && g_vga.key_hook(0x100 | u) != 0)
            {
              continue;
            }

          for (j = 0; j < (int)(sizeof(vt) / sizeof(vt[0])); j++)
            {
              if (vt[j].usage == u)
                {
                  rx_put(vt[j].seq, strlen(vt[j].seq));
                }
            }
        }
    }

  memcpy(g_vga.lastrpt, r, 8);
}

/* For the desktop and the apps it starts */

FAR uint8_t *bao1x_scr_fb(void)
{
  return g_vga.running ? g_vga.fb : NULL;
}

void bao1x_scr_lock(void)
{
  nxmutex_lock(&g_vga.lock);
  mouse_hide();
  cursor(false);
}

void bao1x_scr_unlock(void)
{
  if (g_vga.cursor_on)
    {
      cursor(true);
    }

  mouse_show();
  dcache_flush();
  nxmutex_unlock(&g_vga.lock);
}

void bao1x_scr_arrow(bool on)
{
  bao1x_scr_lock();
  g_vga.arrow_off = !on;
  bao1x_scr_unlock();
}

void bao1x_scr_mouse(FAR int *x, FAR int *y, FAR int *buttons)
{
  *x = g_vga.mx < 0 ? VGA_W / 2 : g_vga.mx;
  *y = g_vga.my < 0 ? VGA_H / 2 : g_vga.my;
  *buttons = g_vga.mbuttons;
}

/* Text in the console font, with bg < 0 for none, scaled by scale; call
 * between bao1x_scr_lock and bao1x_scr_unlock.
 */

void bao1x_scr_text(int x, int y, FAR const char *str, int fg, int bg,
                    int scale)
{
  for (; *str; str++, x += CELL_W * scale)
    {
      unsigned char ch = (unsigned char)*str;
      FAR const uint8_t *glyph;
      int i;
      int j;

      if (ch < 32 || ch > 126)
        {
          ch = ' ';
        }

      glyph = g_font[ch - 32];
      for (i = 0; i < CELL_H * scale; i++)
        {
          int yy = y + i;
          int r = i / scale - 1;
          uint8_t bits = (r >= 0 && r < FONT_H) ? glyph[r] : 0;

          if (yy < 0 || yy >= VGA_H)
            {
              continue;
            }

          for (j = 0; j < CELL_W * scale; j++)
            {
              int xx = x + j;

              if (xx < 0 || xx >= VGA_W)
                {
                  continue;
                }

              if (bits & (0x80 >> (j / scale)))
                {
                  g_vga.fb[yy * VGA_W + xx] = (uint8_t)fg;
                }
              else if (bg >= 0)
                {
                  g_vga.fb[yy * VGA_W + xx] = (uint8_t)bg;
                }
            }
        }
    }
}

/* Where the terminal sits and whether it shows; it keeps its text while
 * hidden.
 */

void bao1x_term_place(int x, int y, int cols, int rows, bool visible)
{
  bao1x_scr_lock();
  if (cols > COLS)
    {
      cols = COLS;
    }

  if (rows > ROWS)
    {
      rows = ROWS;
    }

  g_vga.tx = x;
  g_vga.ty = y;
  g_vga.tcols = cols;
  g_vga.trows = rows;
  g_vga.tvis = visible && g_vga.running;
  if (g_vga.row >= rows)
    {
      int shift = g_vga.row - rows + 1;

      memmove(&g_vga.cch[0][0], &g_vga.cch[shift][0], (ROWS - shift) * COLS);
      memmove(&g_vga.cfg[0][0], &g_vga.cfg[shift][0], (ROWS - shift) * COLS);
      g_vga.row = rows - 1;
    }

  if (g_vga.col >= cols)
    {
      g_vga.col = cols - 1;
    }

  g_vga.cursor_drawn = false;
  term_repaint();
  bao1x_scr_unlock();
}

void bao1x_input_hooks(FAR int (*key)(int key),
                       FAR void (*mouse)(int x, int y, int buttons))
{
  g_vga.key_hook = key;
  g_vga.mouse_hook = mouse;
}

/* The next key event, HID usage with bit 8 set on press, or -1 */

int bao1x_key_event(void)
{
  irqstate_t flags = enter_critical_section();
  int ev = -1;

  if (g_vga.ktail != g_vga.khead)
    {
      ev = g_vga.kev[g_vga.ktail];
      g_vga.ktail = (g_vga.ktail + 1) % 32;
    }

  leave_critical_section(flags);
  return ev;
}

void bao1x_term_input(FAR const char *buf, int n)
{
  rx_put(buf, n);
}

void bao1x_key_flush(void)
{
  irqstate_t flags = enter_critical_section();
  g_vga.ktail = g_vga.khead;
  leave_critical_section(flags);
}

int bao1x_vgacon_register(void)
{
  int r;

  for (r = 0; r < ROWS; r++)
    {
      memset(g_vga.cch[r], ' ', COLS);
      memset(g_vga.cfg[r], FG, COLS);
    }

  g_vga.tcols = COLS;
  g_vga.trows = ROWS;
  g_vga.tvis = true;
  g_hidkbd_report_hook = kbd_report;
  nxmutex_init(&g_vga.lock);
  nxsem_init(&g_vga.rxsem, 0, 0);
  g_vga.fg = FG;
  g_vga.cursor_on = true;
  g_vga.mx = -1;
  return register_driver("/dev/console", &g_vgacon_fops, 0666, NULL);
}

int bao1x_vga_load(void)
{
  uintptr_t base;
  uint32_t i;
  uint32_t cfg;

  g_vga.alloc = kmm_malloc(VGA_BYTES + PAGE);
  if (g_vga.alloc == NULL)
    {
      return -ENOMEM;
    }

  base = ((uintptr_t)g_vga.alloc + PAGE - 1) & ~(uintptr_t)(PAGE - 1);
  g_vga.fb = (FAR uint8_t *)base;
  g_bao1x_fb = g_vga.fb;
  memset(g_vga.fb, BG, VGA_BYTES);
  dcache_flush();

  if (bio_load_code_words(SYNC_CORE, vga_sync_code,
        sizeof(vga_sync_code) / sizeof(vga_sync_code[0])) != 0 ||
      bio_load_code_words(PIXEL_CORE, vga_pixel_code,
        sizeof(vga_pixel_code) / sizeof(vga_pixel_code[0])) != 0 ||
      bio_load_code_words(FEED_CORE, vga_feed_code,
        sizeof(vga_feed_code) / sizeof(vga_feed_code[0])) != 0)
    {
      return -EIO;
    }

  bio_set_divider(SYNC_CORE, VGA_DIV, 0);
  bio_set_divider(PIXEL_CORE, VGA_DIV, 0);

  if (bio_allow_range(VGA_WINDOW, base, VGA_BYTES) != 0)
    {
      return -EIO;
    }

  bio_map_pin(PIN_HSYNC);
  bio_map_pin(PIN_VSYNC);
  for (i = 0; i < COLOUR_PINS; i++)
    {
      uint32_t pc = PIN_COLOUR0 + i - 16u;

      IOX_DRVSELC = (IOX_DRVSELC & ~(3u << (2u * pc))) | (DRV_12MA << (2u * pc));
      bio_map_pin(PIN_COLOUR0 + i);
    }

  cfg = BIO_SFR_CONFIG & ~0x7u;
#ifdef CONFIG_BAO1X_VGA_SNAP
  cfg |= BIO_CONFIG_SNAP_OUT_EN | BIO_CONFIG_SNAP_OUT_WHICH(PIXEL_CORE);
#endif
  BIO_SFR_CONFIG = cfg;
  return OK;
}

void bao1x_vga_started(void)
{
  uintptr_t base = (uintptr_t)g_vga.fb;
  static const char banner[] = "\033[1mDabao\033[0m  NuttX on the Baochip-1x, "
                               "VGA and USB host on the BIO\n\n";

  BIO_SFR_TXF2 = base;
  BIO_SFR_TXF2 = base + VGA_BYTES;
  g_vga.running = true;
  vga_text(banner, sizeof(banner) - 1);
  start_threads();
}

/* The frame and the console with no VGA cores, for emulator runs */

int bao1x_vga_headless(void)
{
  uintptr_t base;

  g_vga.alloc = kmm_malloc(VGA_BYTES + PAGE);
  if (g_vga.alloc == NULL)
    {
      return -ENOMEM;
    }

  base = ((uintptr_t)g_vga.alloc + PAGE - 1) & ~(uintptr_t)(PAGE - 1);
  g_vga.fb = (FAR uint8_t *)base;
  g_bao1x_fb = g_vga.fb;
  memset(g_vga.fb, BG, VGA_BYTES);
  g_vga.running = true;
  start_threads();
  return OK;
}

FAR uint8_t *bao1x_vga_framebuffer(void)
{
  return g_vga.running ? g_vga.fb : NULL;
}
