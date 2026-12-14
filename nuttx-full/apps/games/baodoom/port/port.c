/****************************************************************************
 * apps/games/baodoom/port/port.c
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The Pico SDK calls RP2040 Doom makes, done on NuttX.
 *
 ****************************************************************************/

#include "doomport.h"

#include <stdarg.h>
#include <time.h>
#include <unistd.h>

#undef sem_init
#undef strcasecmp
#undef strncasecmp

static int lower(int c)
{
  return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

int doom_strncasecmp(const char *a, const char *b, size_t n)
{
  for (; n > 0; n--, a++, b++)
    {
      int d = lower((unsigned char)*a) - lower((unsigned char)*b);

      if (d != 0 || *a == 0)
        {
          return d;
        }
    }

  return 0;
}

int doom_strcasecmp(const char *a, const char *b)
{
  return doom_strncasecmp(a, b, (size_t)-1);
}

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static spin_lock_t g_spin[32];

void doomport_panic(const char *fmt, ...)
{
  va_list ap;

  va_start(ap, fmt);
  vprintf(fmt, ap);
  va_end(ap);
  printf("\n");
  exit(1);
}

uint64_t time_us_64(void)
{
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

uint32_t time_us_32(void)
{
  return (uint32_t)time_us_64();
}

void sleep_ms(uint32_t ms)
{
  usleep(ms * 1000u);
}

void sleep_us(uint64_t us)
{
  usleep((useconds_t)us);
}

void busy_wait_us(uint64_t us)
{
  usleep((useconds_t)us);
}

void pico_sem_init(semaphore_t *s, int initial, int max)
{
  sem_init(&s->sem, 0, initial);
  s->max = max;
}

void sem_acquire_blocking(semaphore_t *s)
{
  while (sem_wait(&s->sem) != 0)
    {
    }
}

bool sem_acquire_timeout_ms(semaphore_t *s, uint32_t ms)
{
  struct timespec ts;

  clock_gettime(CLOCK_REALTIME, &ts);
  ts.tv_sec += ms / 1000;
  ts.tv_nsec += (long)(ms % 1000) * 1000000;
  if (ts.tv_nsec >= 1000000000)
    {
      ts.tv_sec++;
      ts.tv_nsec -= 1000000000;
    }

  return sem_timedwait(&s->sem, &ts) == 0;
}

bool sem_try_acquire(semaphore_t *s)
{
  return sem_trywait(&s->sem) == 0;
}

bool sem_release(semaphore_t *s)
{
  int v;
  bool posted = false;

  pthread_mutex_lock(&g_lock);
  sem_getvalue(&s->sem, &v);
  if (v < s->max)
    {
      sem_post(&s->sem);
      posted = true;
    }

  pthread_mutex_unlock(&g_lock);
  return posted;
}

int sem_available(semaphore_t *s)
{
  int v;

  sem_getvalue(&s->sem, &v);
  return v > 0 ? v : 0;
}

void critical_section_init(critical_section_t *cs)
{
  pthread_mutexattr_t a;

  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&cs->m, &a);
}

void critical_section_enter_blocking(critical_section_t *cs)
{
  pthread_mutex_lock(&cs->m);
}

void critical_section_exit(critical_section_t *cs)
{
  pthread_mutex_unlock(&cs->m);
}

spin_lock_t *spin_lock_instance(uint n)
{
  return &g_spin[n & 31];
}

uint32_t spin_lock_blocking(spin_lock_t *lock)
{
  (void)lock;
  return 0;
}

void spin_unlock(spin_lock_t *lock, uint32_t saved)
{
  (void)lock;
  (void)saved;
}

uint32_t save_and_disable_interrupts(void)
{
  return 0;
}

void restore_interrupts(uint32_t saved)
{
  (void)saved;
}

void multicore_launch_core1(void (*entry)(void))
{
  (void)entry;
}
