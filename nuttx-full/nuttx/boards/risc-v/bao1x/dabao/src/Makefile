############################################################################
# boards/risc-v/bao1x/dabao/src/Makefile
#
# Copyright (c) 2026 Armstrong Subero
# SPDX-License-Identifier: Apache-2.0
#
############################################################################

include $(TOPDIR)/Make.defs

CSRCS = bao1x_boot.c bao1x_bringup.c

ifeq ($(CONFIG_BAO1X_BIO),y)
CSRCS += bao1x_bio.c
endif

ifeq ($(CONFIG_BOARDCTL),y)
CSRCS += bao1x_appinit.c
endif

include $(TOPDIR)/boards/Board.mk
