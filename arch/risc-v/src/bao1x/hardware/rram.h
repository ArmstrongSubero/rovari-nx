/*
 * rram.h
 * Armstrong Subero
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * ReRAM (RRAM) storage driver for the Baochip-1x.
 */

#ifndef _HARDWARE_RRAM_H
#define _HARDWARE_RRAM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RRAM_BASE           0x60000000UL
#define RRAM_SIZE           0x00400000UL    /* 4 MB */
#define RRAM_PAGE_SIZE      32              /* bytes per page */

/* Layout, for reference and for the guards below. */
#define RRAM_BOOT0_BASE     0x60000000UL
#define RRAM_BOOT1_BASE     0x60020000UL
#define RRAM_PROGRAM_BASE   0x60060000UL
#define RRAM_PROGRAM_TOP    0x60160000UL

#define RRAM_USER_BASE      0x60160000UL
#define RRAM_USER_TOP       0x603DA000UL    /* one way counters above this */
#define RRAM_USER_SIZE      (RRAM_USER_TOP - RRAM_USER_BASE)  /* ~2.5 MB */

#define RRAM_WRITE_BASE     RRAM_PROGRAM_BASE
#define RRAM_WRITE_TOP      RRAM_USER_TOP

void rram_read(uint32_t addr, uint8_t *buf, uint32_t len);

int rram_write(uint32_t addr, const uint8_t *data, uint32_t len);

int rram_write_page(uint32_t page_addr, const uint8_t *data);

int rram_erase_page(uint32_t page_addr);

/* Address guards checked at compile time */

#if defined(__GNUC__) && !defined(RRAM_DRIVER_IMPL)

extern void __rram_write_target_is_bootloader(void)
    __attribute__((error(
        "rram_write() target is inside boot0 or boot1 (below 0x60060000). "
        "Writing there permanently bricks the board: PROG, USB and the "
        "serial REPL all live inside boot1. Writes start at "
        "RRAM_WRITE_BASE (0x60060000), runtime storage at RRAM_USER_BASE "
        "(0x60160000).")));

extern void __rram_write_target_is_security(void)
    __attribute__((error(
        "rram_write() target is at or above RRAM_USER_TOP (0x603DA000). "
        "That region holds the one-way counters and key slots. Writing "
        "there is irreversible.")));

static inline void __rram_check_addr(uint32_t addr)
{
    if (__builtin_constant_p(addr)) {
        if (addr < RRAM_WRITE_BASE) {
            __rram_write_target_is_bootloader();
        } else if (addr >= RRAM_WRITE_TOP) {
            __rram_write_target_is_security();
        }
    }
}

static inline int __rram_write_guarded(uint32_t addr, const uint8_t *data,
                                       uint32_t len)
{
    __rram_check_addr(addr);
    return rram_write(addr, data, len);
}

static inline int __rram_write_page_guarded(uint32_t page_addr,
                                            const uint8_t *data)
{
    __rram_check_addr(page_addr);
    return rram_write_page(page_addr, data);
}

static inline int __rram_erase_page_guarded(uint32_t page_addr)
{
    __rram_check_addr(page_addr);
    return rram_erase_page(page_addr);
}

#define rram_write(a, d, l)     __rram_write_guarded((a), (d), (l))
#define rram_write_page(a, d)   __rram_write_page_guarded((a), (d))
#define rram_erase_page(a)      __rram_erase_page_guarded((a))

#endif /* __GNUC__ && !RRAM_DRIVER_IMPL */

#ifdef __cplusplus
}
#endif

#endif