#!/usr/bin/env python3
"""P06 WP5: no soft float outside the allowed list.

Reads the MIPS objects tools/ps1/check_link.sh --twin wrote (build/sizecheck_twin), finds every call to a soft-float
or libm routine by function (relocations of jal), and compares the functions with tools/ps1/twin/float_allow.txt.
Exit 0 when every float-calling function is listed; 1 otherwise. Listed functions that no longer call float are
reported (the list should shrink with them).

usage: floatcheck.py [OBJDIR] [ALLOW]
"""
import os
import re
import subprocess
import sys

FLOAT = re.compile(r"^(__(add|sub|mul|div|neg|cmp|eq|ne|lt|le|gt|ge|unord)[sd]f[23]|__fix(uns)?[sd]f[sd]i|"
                   r"__float(un)?si[sd]f|__float(un)?di[sd]f|__extendsfdf2|__truncdfsf2|"
                   r"(atan2|atan|sqrt|sin|cos|tan|pow|exp|log|floor|ceil|fmod|lrint|rint|round|fabs)f?)$")


def calls(objdir):
    out = {}
    for name in sorted(os.listdir(objdir)):
        if not name.endswith(".o"):
            continue
        f = name[:-2]
        text = subprocess.run(["mipsel-none-elf-objdump", "-dr", os.path.join(objdir, name)],
                              capture_output=True, text=True, check=True).stdout
        fn = None
        for line in text.splitlines():
            m = re.match(r"^[0-9a-f]+ <(.+)>:$", line)
            if m:
                fn = m.group(1)
                continue
            m = re.search(r"R_MIPS_26\s+(\S+)", line)
            if m and fn and FLOAT.match(m.group(1)):
                out.setdefault((f, fn), []).append(m.group(1))
    return out


def main():
    objdir = sys.argv[1] if len(sys.argv) > 1 else "build/sizecheck_twin"
    allowf = sys.argv[2] if len(sys.argv) > 2 else "tools/ps1/twin/float_allow.txt"
    allow = {}
    for line in open(allowf):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        key = tuple(line.split("|")[0].split())
        allow[key] = line
    found = calls(objdir)
    bad = sorted(k for k in found if k not in allow)
    stale = sorted(k for k in allow if k not in found)
    n = sum(len(v) for v in found.values())
    print(f"floatcheck: {n} float call sites in {len(found)} functions, {len(found) - len(bad)} allowed "
          f"({len(allow)} listed)")
    for k in bad:
        print(f"  NOT ALLOWED {k[0]}.c {k[1]}: {', '.join(sorted(set(found[k])))}")
    for k in stale:
        print(f"  listed but float-free now: {k[0]}.c {k[1]}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
