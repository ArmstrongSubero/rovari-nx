#!/usr/bin/env python3
#
# gen_builtins.py: turns the Lua apps in apps/ into apps_builtin.c
#
# Copyright (c) 2026 Armstrong Subero
# SPDX-License-Identifier: Apache-2.0
#
# Usage: python3 gen_builtins.py
#
# Each apps/NAME.lua becomes a built in app called Name, in the order
# listed in ORDER (others follow, sorted).

import os

ORDER = ["snake", "breakout", "paint", "stars"]

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, "apps")
names = [n[:-4] for n in sorted(os.listdir(src)) if n.endswith(".lua")]
names = [n for n in ORDER if n in names] + [n for n in names if n not in ORDER]

out = []
out.append("/" + "*" * 76)
out.append(" * apps/graphics/baodesk/apps_builtin.c")
out.append(" *")
out.append(" * Copyright (c) 2026 Armstrong Subero")
out.append(" * SPDX-License-Identifier: Apache-2.0")
out.append(" *")
out.append(" * Made by gen_builtins.py from the Lua apps in apps/. Edit those, then")
out.append(" * run it again.")
out.append(" *")
out.append(" " + "*" * 76 + "/")
out.append("")
out.append('#include "desk.h"')
out.append("")
for n in names:
    with open(os.path.join(src, n + ".lua")) as f:
        text = f.read()
    out.append("static const char g_src_%s[] =" % n)
    for line in text.splitlines():
        esc = line.replace("\\", "\\\\").replace('"', '\\"')
        out.append('  "%s\\n"' % esc)
    out.append("  ;")
    out.append("")
out.append("const struct desk_builtin_s g_desk_builtins[] =")
out.append("{")
for n in names:
    out.append('  { "%s", g_src_%s },' % (n.capitalize(), n))
out.append("};")
out.append("")
out.append("const int g_desk_nbuiltins = %d;" % len(names))
with open(os.path.join(here, "apps_builtin.c"), "w") as f:
    f.write("\n".join(out) + "\n")
print("apps_builtin.c: %s" % ", ".join(names))
