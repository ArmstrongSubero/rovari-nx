#!/usr/bin/env python3
#
# install.py
# Armstrong Subero
#
# Copyright (c) 2026 Armstrong Subero
# SPDX-License-Identifier: Apache-2.0
#
# Adds the Baochip-1x port, the desktop and Doom to a NuttX 12.12 tree.
#
# Run it as python3 install.py /path/to/nuttx [/path/to/apps]

import os
import shutil
import sys

CHIP_ENTRY = '''config ARCH_CHIP_BAO1X
	bool "Baochip-1x"
	select ARCH_RV32
	select ARCH_RV_ISA_M
	select ARCH_RV_ISA_A
	select ARCH_RV_ISA_C
	---help---
		Baochip-1x, a VexRiscv RV32IMAC core at 350 MHz with 4 MB of
		RRAM and 2 MB of SRAM.

'''
CHIP_NAME = '\tdefault "bao1x"                 if ARCH_CHIP_BAO1X\n'
CHIP_SOURCE = 'if ARCH_CHIP_BAO1X\nsource "arch/risc-v/src/bao1x/Kconfig"\nendif\n'

BOARD_ENTRY = '''config ARCH_BOARD_DABAO
	bool "Dabao board"
	depends on ARCH_CHIP_BAO1X
	---help---
		The Dabao board with the Baochip-1x.

'''
BOARD_NAME = '\tdefault "dabao"                        if ARCH_BOARD_DABAO\n'
BOARD_SOURCE = 'if ARCH_BOARD_DABAO\nsource "boards/risc-v/bao1x/dabao/Kconfig"\nendif\n'


def insert_before(text, anchor, new, path):
    if new in text:
        return text
    if anchor not in text:
        sys.exit("%s: anchor not found: %r" % (path, anchor.strip()))
    return text.replace(anchor, new + anchor, 1)


def patch(path, edits):
    with open(path) as f:
        text = f.read()
    for anchor, new in edits:
        text = insert_before(text, anchor, new, path)
    with open(path, "w") as f:
        f.write(text)


def insert_source(path):
    line = 'source "boards/risc-v/fe310/hifive1-revb/Kconfig"\n'
    with open(path) as f:
        text = f.read()
    if BOARD_SOURCE in text:
        return
    at = text.find(line)
    if at < 0:
        sys.exit("%s: anchor not found: %r" % (path, line.strip()))
    at = text.rfind("\n", 0, at - 1) + 1
    with open(path, "w") as f:
        f.write(text[:at] + BOARD_SOURCE + text[at:])


MOUSE_MARK = "bao1x: boot protocol"
MOUSE_EDITS = [
    ("  uint8_t                 nwaiters;     /* Number of threads waiting for mouse data */\n",
     "  uint8_t                 ifno;         /* Interface number (bao1x: boot protocol) */\n"),
    ("                found = USBHOST_IFFOUND;\n",
     "                priv->ifno = ((FAR struct usb_ifdesc_s *)configdesc)->ifno;\n"),
    ("  priv->crefs++;\n  DEBUGASSERT(priv->crefs == 2);\n",
     """  /* bao1x: boot protocol. This driver reads boot reports (buttons, X, Y,
   * wheel), and a mouse comes out of reset in report protocol, whose
   * reports can start with a report ID or pack X and Y in 12 bits.
   */

  {
    FAR struct usbhost_hubport_s *hport = priv->usbclass.hport;
    FAR struct usb_ctrlreq_s *req;
    FAR uint8_t *buf;
    size_t maxlen;

    if (DRVR_ALLOC(hport->drvr, &buf, &maxlen) >= 0)
      {
        req = (FAR struct usb_ctrlreq_s *)buf;
        req->type = USB_REQ_DIR_OUT | USB_REQ_TYPE_CLASS |
                    USB_REQ_RECIPIENT_INTERFACE;
        req->req = USBHID_REQUEST_SETPROTOCOL;
        req->value[0] = 0;
        req->value[1] = 0;
        req->index[0] = priv->ifno;
        req->index[1] = 0;
        req->len[0] = 0;
        req->len[1] = 0;
        DRVR_CTRLOUT(hport->drvr, hport->ep0, req, NULL);
        req->req = USBHID_REQUEST_SETIDLE;
        DRVR_CTRLOUT(hport->drvr, hport->ep0, req, NULL);
        DRVR_FREE(hport->drvr, buf);
      }
  }

"""),
]


def patch_mouse(path):
    with open(path) as f:
        text = f.read()
    if MOUSE_MARK in text:
        return
    for anchor, new in MOUSE_EDITS:
        if text.count(anchor) != 1:
            sys.exit("%s: anchor not found once: %r" % (path, anchor.strip()))
        if anchor.startswith("  priv->crefs++"):
            text = text.replace(anchor, new + anchor, 1)
        else:
            text = text.replace(anchor, anchor + new, 1)
    with open(path, "w") as f:
        f.write(text)


KBD_BAD = "  int devno = 'a' - priv->devchar;\n"
KBD_GOOD = "  int devno = priv->devchar - 'a';    /* bao1x: was 'a' - devchar */\n"


HOOK_MARK = "bao1x: report hook"
HOOK_DECL_AT = "static int usbhost_extract_keys(FAR struct usbhost_state_s *priv)\n{\n"
HOOK_DECL = ("/* bao1x: report hook. Every keyboard report, for the VGA console's keys\n"
             " * with no ASCII and for games that need presses and releases.\n"
             " */\n\n"
             "FAR void (*g_hidkbd_report_hook)(FAR const uint8_t *report);\n\n")
HOOK_CALL_AT = "  bool newstate;\n\n  /* Add the newly received keystrokes to our internal buffer */\n"
HOOK_CALL = ("  if (g_hidkbd_report_hook != NULL)\n"
             "    {\n"
             "      g_hidkbd_report_hook(priv->tbuffer);\n"
             "    }\n\n")


def patch_kbd(path):
    with open(path) as f:
        text = f.read()
    if KBD_GOOD not in text:
        if text.count(KBD_BAD) != 1:
            sys.exit("%s: anchor not found once: %r" % (path, KBD_BAD.strip()))
        text = text.replace(KBD_BAD, KBD_GOOD, 1)
    if HOOK_MARK not in text:
        for anchor in (HOOK_DECL_AT, HOOK_CALL_AT):
            if text.count(anchor) != 1:
                sys.exit("%s: anchor not found once: %r" % (path, anchor.strip()))
        text = text.replace(HOOK_DECL_AT, HOOK_DECL + HOOK_DECL_AT, 1)
        text = text.replace(HOOK_CALL_AT, "  bool newstate;\n\n" + HOOK_CALL +
                            HOOK_CALL_AT[len("  bool newstate;\n\n"):], 1)
    with open(path, "w") as f:
        f.write(text)


def main():
    if len(sys.argv) not in (2, 3) or not os.path.isfile(os.path.join(sys.argv[1], "arch", "risc-v", "Kconfig")):
        sys.exit("usage: python3 install.py /path/to/nuttx [/path/to/apps]")

    here = os.path.dirname(os.path.abspath(__file__))
    nuttx = sys.argv[1]

    for rel in ("arch/risc-v/include/bao1x", "arch/risc-v/src/bao1x", "boards/risc-v/bao1x"):
        shutil.copytree(os.path.join(here, rel), os.path.join(nuttx, rel), dirs_exist_ok=True)

    patch(os.path.join(nuttx, "arch", "risc-v", "Kconfig"), [
        ("config ARCH_CHIP_FE310\n", CHIP_ENTRY),
        ('\tdefault "fe310"                 if ARCH_CHIP_FE310\n', CHIP_NAME),
        ('if ARCH_CHIP_FE310\nsource "arch/risc-v/src/fe310/Kconfig"\nendif\n', CHIP_SOURCE),
    ])
    patch(os.path.join(nuttx, "boards", "Kconfig"), [
        ("config ARCH_BOARD_HIFIVE1_REVB\n", BOARD_ENTRY),
        ('\tdefault "hifive1-revb"                 if ARCH_BOARD_HIFIVE1_REVB\n', BOARD_NAME),
    ])
    insert_source(os.path.join(nuttx, "boards", "Kconfig"))
    patch_mouse(os.path.join(nuttx, "drivers", "usbhost", "usbhost_hidmouse.c"))
    patch_kbd(os.path.join(nuttx, "drivers", "usbhost", "usbhost_hidkbd.c"))
    print("Baochip-1x port installed in", nuttx)

    apps = sys.argv[2] if len(sys.argv) == 3 else \
        os.path.join(os.path.dirname(os.path.abspath(nuttx)), "apps")
    if os.path.isdir(os.path.join(apps, "graphics")):
        for rel in (os.path.join("graphics", "baodesk"), os.path.join("games", "baodoom")):
            shutil.copytree(os.path.join(here, "apps", rel), os.path.join(apps, rel),
                            dirs_exist_ok=True,
                            ignore=shutil.ignore_patterns("rp2040-doom"))
            print("App installed in", os.path.join(apps, rel))
    else:
        print("No apps tree at", apps, "so the desktop and Doom apps were not installed")


if __name__ == "__main__":
    main()
