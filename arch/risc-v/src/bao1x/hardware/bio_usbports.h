/*
 * bio_usbports.h
 * Armstrong Subero
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef HARDWARE_BIO_USBPORTS_H
#define HARDWARE_BIO_USBPORTS_H

#include <stdint.h>

#define BIO_USBP_CORE           3u
#define BIO_USBP_MAX            3

/* line states from bio_usbp_line_state */
#define BIO_USBP_LINE_NONE      0       /* nothing attached */
#define BIO_USBP_LINE_LOW       1       /* low speed device (DM high) */
#define BIO_USBP_LINE_FULL      2       /* full speed device (DP high) */
#define BIO_USBP_LINE_BOTH      3       /* both lines high, not a USB state */

/* results */
#define BIO_USBP_OK             0
#define BIO_USBP_NAK            1
#define BIO_USBP_E_TIMEOUT      (-1)    /* the device said nothing */
#define BIO_USBP_E_STALL        (-2)
#define BIO_USBP_E_CRC          (-3)
#define BIO_USBP_E_PROTOCOL     (-4)
#define BIO_USBP_E_CORE         (-5)    /* the BIO core did not answer */
#define BIO_USBP_E_NODEVICE     (-6)
#define BIO_USBP_E_ARG          (-7)

typedef struct {
    uint32_t transactions;
    uint32_t timeouts;
    uint32_t naks;
    uint32_t crc_errors;
    uint32_t bad_packets;
    uint32_t retries;
} bio_usbp_stats_t;

int bio_usbp_load(const uint8_t *dp, const uint8_t *dm, int ports);
void bio_usbp_started(void);
/* load, start core 3 alone, started */
int bio_usbp_init(const uint8_t *dp, const uint8_t *dm, int ports);
void bio_usbp_stop(void);
int bio_usbp_ports(void);

int bio_usbp_line_state(int port);
int bio_usbp_set_speed(int port, int full);
int bio_usbp_speed(int port);
int bio_usbp_keepalive(int port, int on);
/* SE0 on the socket until release; the keep alive is turned off first */
int bio_usbp_reset_hold(int port);
int bio_usbp_reset_release(int port);
/* hold, 50 ms, release, keep alive on */
int bio_usbp_bus_reset(int port);

int bio_usbp_setup(int port, uint8_t addr, const uint8_t setup[8]);
int bio_usbp_in(int port, uint8_t addr, uint8_t ep, int *toggle, uint8_t *data, int max, int *nak);
int bio_usbp_out(int port, uint8_t addr, uint8_t ep, int toggle, const uint8_t *data, int n);

int bio_usbp_control(int port, uint8_t addr, int mps0, const uint8_t setup[8], uint8_t *data, int len);

const bio_usbp_stats_t *bio_usbp_stats(void);

/* Supplied by the program, waits this many microseconds */
void bio_usbp_delay_us(uint32_t us);

#endif
