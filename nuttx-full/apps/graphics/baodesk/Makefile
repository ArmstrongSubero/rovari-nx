############################################################################
# apps/graphics/baodesk/Makefile
#
# Copyright (c) 2026 Armstrong Subero
# SPDX-License-Identifier: Apache-2.0
#
############################################################################

include $(APPDIR)/Make.defs

PROGNAME  = desktop
PRIORITY  = $(CONFIG_GRAPHICS_BAODESK_PRIORITY)
STACKSIZE = $(CONFIG_GRAPHICS_BAODESK_STACKSIZE)
MODULE    = $(CONFIG_GRAPHICS_BAODESK)

MAINSRC = desktop.c
CSRCS   = gfx.c luascreen.c apps_builtin.c

# The screen module is also there for scripts run with lua in the shell

LUAMODNAME = screen

include $(APPDIR)/interpreters/lua/Module.mk

include $(APPDIR)/Application.mk
