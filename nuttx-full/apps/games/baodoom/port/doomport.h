/****************************************************************************
 * apps/games/baodoom/port/doomport.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Included first in every RP2040 Doom file built for NuttX: the pieces of
 * the Pico SDK the game calls, done with NuttX threads, semaphores and
 * clocks. The second RP2040 core becomes a thread.
 *
 ****************************************************************************/

#ifndef __BAODOOM_DOOMPORT_H
#define __BAODOOM_DOOMPORT_H

#include <nuttx/config.h>

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <semaphore.h>
#include <pthread.h>

/* NuttX's true and false are casts, which #if cannot evaluate */

#ifndef __cplusplus
#  undef true
#  undef false
#  define true 1
#  define false 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

#ifndef PICO_ON_DEVICE
#  define PICO_ON_DEVICE 0
#endif
#define PICO_BUILD          1
#define LIB_PICO_STDLIB     1
#define NUTTX_DOOM          1

typedef unsigned int uint;

#define DOOM_WHX_RRAM       0x60160000u
#define TINY_WAD_ADDR       DOOM_WHX_RRAM

/* Placement and inlining attributes from the SDK */

#define __not_in_flash(s)
#define __not_in_flash_func(f)            f
#define __no_inline_not_in_flash_func(f)  __attribute__((noinline)) f
#define __time_critical_func(f)           f
#define __scratch_x(s)
#define __scratch_y(s)
#define __noinline                        __attribute__((noinline))
#ifndef __aligned
#  define __aligned(x)                    __attribute__((aligned(x)))
#endif
#define __force_inline                    inline __attribute__((always_inline))
#ifndef __packed
#  define __packed                        __attribute__((packed))
#endif
#ifndef __unused
#  define __unused                        __attribute__((unused))
#endif
#define get_core_num()                    0
#define hw_divider_u32_quotient_inlined(a, b)  ((uint32_t)(a) / (uint32_t)(b))
#define hw_divider_s32_quotient_inlined(a, b)  ((int32_t)(a) / (int32_t)(b))
#define __compiler_memory_barrier()       __asm__ volatile ("" ::: "memory")
#define __breakpoint()                    abort()
#define tight_loop_contents()             ((void)0)
#ifndef count_of
#  define count_of(a)                     (sizeof(a) / sizeof((a)[0]))
#endif
#ifndef __STRING
#  define __STRING(x)                     #x
#endif
#ifndef __CONCAT
#  define __CONCAT(a, b)                  a ## b
#endif
#ifndef __XSTRING
#  define __XSTRING(x)                    __STRING(x)
#endif

#define panic(...)          doomport_panic(__VA_ARGS__)
#define hard_assert(x)      ((void)0)
#define bi_decl(...)
#define CU_REGISTER_DEBUG_PINS(...)
#define CU_SELECT_DEBUG_PINS(...)
#define DEBUG_PINS_SET(...)               ((void)0)
#define DEBUG_PINS_CLR(...)               ((void)0)
#define DEBUG_PINS_XOR(...)               ((void)0)

void doomport_panic(const char *fmt, ...) __attribute__((noreturn));

int doom_strcasecmp(const char *a, const char *b);
int doom_strncasecmp(const char *a, const char *b, size_t n);
#define strcasecmp(a, b)                  doom_strcasecmp((a), (b))
#define strncasecmp(a, b, n)              doom_strncasecmp((a), (b), (n))

/* Arithmetic helpers */

#define __mul_instruction(a, b)           ((a) * (b))
#define __fast_mul(a, b)                  ((a) * (b))

/* GPIO: no pins are driven by the game here */

#define GPIO_OUT                          1
#define GPIO_IN                           0
#define gpio_init(p)                      ((void)(p))
#define gpio_put(p, v)                    ((void)(p), (void)(v))
#define gpio_set_dir(p, d)                ((void)(p), (void)(d))
#define gpio_pull_up(p)                   ((void)(p))
#define gpio_set_function(p, f)           ((void)(p), (void)(f))
#define gpio_set_drive_strength(p, s)     ((void)(p), (void)(s))
#define gpio_debug_pins_init()            ((void)0)

/* Time */

uint32_t time_us_32(void);
uint64_t time_us_64(void);
void sleep_ms(uint32_t ms);
void sleep_us(uint64_t us);
void busy_wait_us(uint64_t us);

/* Semaphores, as the SDK has them: an initial count and a limit */

typedef struct
{
  sem_t sem;
  int max;
} semaphore_t;

void pico_sem_init(semaphore_t *s, int initial, int max);
void sem_acquire_blocking(semaphore_t *s);
bool sem_acquire_timeout_ms(semaphore_t *s, uint32_t ms);
bool sem_try_acquire(semaphore_t *s);
bool sem_release(semaphore_t *s);
int sem_available(semaphore_t *s);

#define sem_init(s, i, m)                 pico_sem_init((s), (i), (m))

/* Critical sections and spin locks: one lock between the two threads */

typedef struct
{
  pthread_mutex_t m;
} critical_section_t;

void critical_section_init(critical_section_t *cs);
void critical_section_enter_blocking(critical_section_t *cs);
void critical_section_exit(critical_section_t *cs);

typedef uint32_t spin_lock_t;
spin_lock_t *spin_lock_instance(uint n);
uint32_t spin_lock_blocking(spin_lock_t *lock);
void spin_unlock(spin_lock_t *lock, uint32_t saved);
uint32_t save_and_disable_interrupts(void);
void restore_interrupts(uint32_t saved);

/* The second core */

void multicore_launch_core1(void (*entry)(void));

#ifdef __cplusplus
}
#endif

#endif /* __BAODOOM_DOOMPORT_H */
