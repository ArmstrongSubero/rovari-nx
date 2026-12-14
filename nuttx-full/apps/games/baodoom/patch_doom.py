#!/usr/bin/env python3
#
# patch_doom.py: the changes RP2040 Doom needs to build and run on NuttX
#
# Copyright (c) 2026 Armstrong Subero
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Usage: python3 patch_doom.py rp2040-doom
#
# Run by the Makefile after it fetches RP2040 Doom. Running it again
# changes nothing.

import os
import sys

MARK = "/* baodoom */"


def edit(path, pairs):
    with open(path) as f:
        text = f.read()
    if MARK in text:
        return
    for old, new, count in pairs:
        n = text.count(old)
        if n != count:
            sys.exit("%s: expected %d of %r, found %d" % (path, count, old[:60], n))
        text = text.replace(old, new)
    with open(path, "w") as f:
        f.write(MARK + "\n" + text)


def main():
    root = sys.argv[1]
    src = os.path.join(root, "src")

    # One CPU here: core 1's turn in a frame is taken on the spot, and each
    # finished frame goes to the screen straight away. The host only stats
    # need the C++ library, which NuttX does not have.
    edit(os.path.join(src, "pd_render.cpp"), [
        ("#include <set>\n", "", 1),
        ('#include "../whd_gen/statsomizer.h"\n\nstd::set<int> textures, patches;\n'
         'statsomizer tex_count("texcount"), patch_count("patchcount");\n'
         'statsomizer patch_decoder_size("patch decoder size");\n',
         'struct nx_set { void clear() {} void insert(int) {} int size() { return 0; } };\n'
         'struct statsomizer { constexpr statsomizer(const char *) {} void record(int) {}\n'
         '  void record_print(int) {} void print_summary() const {} void reset() {} };\n'
         'static nx_set textures, patches;\n'
         'static statsomizer tex_count("texcount"), patch_count("patchcount");\n'
         'static statsomizer patch_decoder_size("patch decoder size");\n', 1),
        ("#include <algorithm>\n", "#include \"nx_algorithm.h\"\n", 1),
        ("    sem_release(&core0_done);\n    sem_acquire_blocking(&core1_done);\n",
         "    sem_release(&core0_done);\n    pd_core1_loop();\n    sem_acquire_blocking(&core1_done);\n", 1),
        ("    sem_release(&render_frame_ready);\n",
         "    sem_release(&render_frame_ready);\n    I_NuttxPresent();\n", 3),
        ("void draw_cast_sprite(int sprite_lump);\n",
         "void draw_cast_sprite(int sprite_lump);\nextern \"C\" void I_NuttxPresent(void);\n", 1),
    ])

    # A 32 bit build with full pointers: neither of the two sizes checked
    # for, and the game data is built in rather than made into a header
    edit(os.path.join(src, "doom", "p_mobj.h"), [
        ("#if PICO_BUILD && !DEBUG_MOBJ\n", "#if PICO_BUILD && !DEBUG_MOBJ && !NUTTX_DOOM\n", 1),
    ])
    edit(os.path.join(src, "w_file_memory.c"), [
        ("#if PICO_ON_DEVICE\n#ifndef TINY_WAD_ADDR", "#if PICO_ON_DEVICE || NUTTX_DOOM\n#ifndef TINY_WAD_ADDR", 1),
        ('#if !PICO_ON_DEVICE\n#include "tiny.whd.h"', '#if !PICO_ON_DEVICE && !NUTTX_DOOM\n#include "tiny.whd.h"', 1),
    ])

    # Quitting goes back to the desktop
    edit(os.path.join(src, "pico", "i_system.c"), [
        ("void __attribute((noreturn)) I_Quit (void)\n{\n",
         "void nx_doom_quit(void) __attribute__((noreturn));\n"
         "void __attribute((noreturn)) I_Quit (void)\n{\n    nx_doom_quit();\n", 1),
    ])


if __name__ == "__main__":
    main()
