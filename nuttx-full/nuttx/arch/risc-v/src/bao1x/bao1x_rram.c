/*
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * ReRAM driver for the Baochip-1x.
 * Based on the Xous bao1x-hal rram.rs by bunnie/CrossBar.
 *
 * NuttX port (arch/risc-v/src/bao1x/bao1x_rram.c): the Dabao SDK's
 * hardware_rram/rram.c with its platform helpers mapped to NuttX's, the
 * same write sequence, guards and checks.
 *
 * Write sequence per page:
 *   1. Write 4 x 64-bit words to the target address (normal mode)
 *   2. Switch RRC to command mode
 *   3. Write 0x5200 (load buffer command)
 *   4. Write 0x9528 (flush/commit command)
 *   5. Switch RRC back to normal mode
 *   6. Flush VexRiscv data cache
 *   7. Verify by readback
 *
 * Steps 1 through 5 run with mstatus.MIE clear. The controller commits the
 * staged buffer to the last address touched, and an interrupt handler
 * executes from ReRAM, so a handler entered mid sequence redirects the
 * write to the handler's own address. On A0 silicon the hardware write
 * protection over the boot partitions does not stop this, so a misdirected
 * commit can corrupt boot0 or boot1 and leave the part unable to boot.
 */

/* Tell rram.h not to install the call-site guard macros here, or they
 * would rewrite the function definitions below. */
#define RRAM_DRIVER_IMPL
#include <nuttx/config.h>
#include <assert.h>
#include <nuttx/irq.h>
#include "hardware/rram.h"

/* NuttX port: the SDK's platform helpers, the same instructions */

#define RRC_CR                      (*(volatile uint32_t *)0x40000000u)
#define SEVS_ASSERT(x)              DEBUGASSERT(x)
#define SEVS_REQUIRE_NOT_NULL(p)    DEBUGASSERT((p) != NULL)
#define critical_enter()            ((uint32_t)up_irq_save())
#define critical_exit(s)            up_irq_restore((irqstate_t)(s))

static inline void memory_fence(void)
{
    __asm__ volatile ("fence" ::: "memory");
}

#define RRC_LOAD_BUFFER     0x5200
#define RRC_WRITE_BUFFER    0x9528
#define RRC_CR_SECURITY     0xFC00u
#define RRC_CR_NORMAL       (RRC_CR_SECURITY | 0x0u)
#define RRC_CR_WRITE_CMD    (RRC_CR_SECURITY | 0x2u)

#define RRAM_WRITE_RETRIES  2

static void cache_flush(void)
{
    __asm__ volatile (
        "fence.i\n"
        ".word 0x500F\n"
        "nop\n"
        "nop\n"
        "nop\n"
        "nop\n"
        ::: "memory"
    );
}

void rram_read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    SEVS_REQUIRE_NOT_NULL(buf);
    /* Flush cache first to get fresh data */
    cache_flush();
    for (uint32_t i = 0; i < len; i++)
        buf[i] = *(volatile uint8_t *)(uintptr_t)(addr + i);
}

static int write_page_raw(uint32_t page_addr, const uint8_t *data)
{
    SEVS_ASSERT(RRAM_PAGE_SIZE == 32);
    SEVS_REQUIRE_NOT_NULL(data);

    uint32_t irq_state = critical_enter();

    /* Normal mode: write 4 x 64-bit words */
    RRC_CR = RRC_CR_NORMAL;
    memory_fence();

    /* Assemble the four 64 bit words from bytes. data is often a byte
     * buffer with no particular alignment, and a 64 bit load through it
     * would trap here, inside the critical section. */
    volatile uint64_t *dst = (volatile uint64_t *)(uintptr_t)page_addr;
    for (int i = 0; i < 4; i++) {
        uint64_t w = 0;
        for (int b = 7; b >= 0; b--)
            w = (w << 8) | data[i * 8 + b];
        dst[i] = w;
        memory_fence();
    }

    /* Command mode: load + flush */
    RRC_CR = RRC_CR_WRITE_CMD;
    memory_fence();

    *(volatile uint32_t *)(uintptr_t)page_addr = RRC_LOAD_BUFFER;
    memory_fence();

    *(volatile uint32_t *)(uintptr_t)page_addr = RRC_WRITE_BUFFER;
    memory_fence();

    /* Back to normal */
    RRC_CR = RRC_CR_NORMAL;
    memory_fence();

    /* Flush data cache */
    cache_flush();

    critical_exit(irq_state);

    return 0;
}

/*
 * Verify a page by reading back and comparing.
 */
static int verify_page(uint32_t page_addr, const uint8_t *expected)
{
    SEVS_ASSERT(RRAM_PAGE_SIZE == 32);

    cache_flush();
    for (int i = 0; i < RRAM_PAGE_SIZE; i++) {
        uint8_t rb = *(volatile uint8_t *)(uintptr_t)(page_addr + i);
        if (rb != expected[i])
            return -1;
    }
    return 0;
}

int rram_write_page(uint32_t page_addr, const uint8_t *data)
{
    SEVS_ASSERT(RRAM_PAGE_SIZE == 32);
    SEVS_ASSERT(RRAM_USER_BASE < RRAM_USER_TOP);
    SEVS_REQUIRE_NOT_NULL(data);
    /* Bounds check, written so no sum can wrap. */
    if (page_addr < RRAM_WRITE_BASE || page_addr >= RRAM_USER_TOP)
        return -1;
    if (RRAM_USER_TOP - page_addr < RRAM_PAGE_SIZE)
        return -1;
    if (page_addr & (RRAM_PAGE_SIZE - 1))
        return -1;

    /* Write with retry and verification */
    for (int attempt = 0; attempt < RRAM_WRITE_RETRIES; attempt++) {
        write_page_raw(page_addr, data);
        if (verify_page(page_addr, data) == 0)
            return 0;
    }
    return -2;
}

int rram_erase_page(uint32_t page_addr)
{
    SEVS_ASSERT(RRAM_PAGE_SIZE == 32);

    uint8_t ff[RRAM_PAGE_SIZE];
    for (int i = 0; i < RRAM_PAGE_SIZE; i++)
        ff[i] = 0xFF;
    return rram_write_page(page_addr, ff);
}

int rram_write(uint32_t addr, const uint8_t *data, uint32_t len)
{
    SEVS_ASSERT(RRAM_USER_BASE < RRAM_USER_TOP);
    SEVS_REQUIRE_NOT_NULL(data);
    if (addr < RRAM_WRITE_BASE || addr >= RRAM_USER_TOP)
        return -1;
    if (len > RRAM_USER_TOP - addr)
        return -1;
    if (len == 0)
        return 0;

    uint8_t page_buf[RRAM_PAGE_SIZE];

    /* Handle ragged start (unaligned beginning) */
    uint32_t offset_in_page = addr & (RRAM_PAGE_SIZE - 1);
    if (offset_in_page != 0) {
        uint32_t page_start = addr & ~(RRAM_PAGE_SIZE - 1);
        uint32_t copy_len = RRAM_PAGE_SIZE - offset_in_page;
        if (copy_len > len) copy_len = len;

        /* Read existing page */
        rram_read(page_start, page_buf, RRAM_PAGE_SIZE);

        /* Patch in new data */
        for (uint32_t i = 0; i < copy_len; i++)
            page_buf[offset_in_page + i] = data[i];

        int rc = rram_write_page(page_start, page_buf);
        if (rc != 0) return rc;

        data += copy_len;
        addr += copy_len;
        len -= copy_len;
    }

    /* Handle full aligned pages */
    for (int s_guard = 0; s_guard < 100000 && (len >= RRAM_PAGE_SIZE); s_guard++) {
        int rc = rram_write_page(addr, data);
        if (rc != 0) return rc;

        data += RRAM_PAGE_SIZE;
        addr += RRAM_PAGE_SIZE;
        len -= RRAM_PAGE_SIZE;
    }

    /* Handle ragged end */
    if (len > 0) {
        uint32_t page_start = addr;

        /* Read existing page */
        rram_read(page_start, page_buf, RRAM_PAGE_SIZE);

        /* Patch in new data */
        for (uint32_t i = 0; i < len; i++)
            page_buf[i] = data[i];

        int rc = rram_write_page(page_start, page_buf);
        if (rc != 0) return rc;
    }

    return 0;
}