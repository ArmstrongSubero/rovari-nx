/*
 * bao1x_bringup.c
 * Armstrong Subero
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 */

#include <nuttx/config.h>

#include <errno.h>
#include <debug.h>

#include <nuttx/board.h>
#include <nuttx/fs/fs.h>
#include <sched.h>

#include "dabao.h"

#ifdef CONFIG_GRAPHICS_BAODESK
int desktop_main(int argc, FAR char *argv[]);
#endif

int bao1x_bringup(void)
{
  int ret = OK;

#ifdef CONFIG_FS_PROCFS
  ret = nx_mount(NULL, "/proc", "procfs", 0, NULL);
  if (ret < 0)
    {
      serr("ERROR: Failed to mount procfs at /proc: %d\n", ret);
    }
#endif

#ifdef CONFIG_BAO1X_BIO
  ret = bao1x_bio_start();
  if (ret < 0)
    {
      serr("ERROR: BIO start failed: %d\n", ret);
    }
#endif

#ifdef CONFIG_GRAPHICS_BAODESK

  if (task_create("desktop", CONFIG_GRAPHICS_BAODESK_PRIORITY,
                  CONFIG_GRAPHICS_BAODESK_STACKSIZE, desktop_main,
                  NULL) < 0)
    {
      serr("ERROR: the desktop did not start\n");
    }
#endif

  return ret;
}
