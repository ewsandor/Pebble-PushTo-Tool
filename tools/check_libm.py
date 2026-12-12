#!/usr/bin/env python3
"""Fail the build when an app ELF links any member of newlib's libm.

The soft-float libm costs flash and RAM on the 64 KB watches and its wrappers pull in
newlib's errno and reentrancy state (issues #27, #28, #105, #120). App code uses
src/c/astro/astro_math.h instead (sqrt, atan2, sincos, exp/log, floor, lround,
fmin/fmax, isfinite).

DENY SET
--------
Every global defined symbol of every libm.a under the SDK toolchain's
arm-none-eabi/lib (all multilib variants, unioned), so a function added to newlib or
pulled in by a new call is caught without editing a list. Plus EXTRA_DENIED, the newlib
errno/reentrancy state the libm wrappers drag in.

libm.a and libc.a both define a few helpers (__fpclassifyd, frexp, ldexp, modf, scalbn,
copysign, isnan, isinf, finite, nan and their float forms; measured on the installed
SDK, identical in every variant). The linker resolves them from whichever archive comes
first, so an ELF cannot show which one it used. They are math.h functions with
astro_math.h replacements, so they stay in the deny set; do not add them to the
app. A libc routine that legitimately needs one (strtod, a float printf) would show up
here as a real cost, and is the case for an --allow entry, which is deliberately absent.

MATCHING
--------
Only defined symbols of ELF `nm` types T D B R W V (uppercase: linked, global) count,
matched by exact name. Lowercase symbols are local: libm members' own statics (`one`,
`zero`, ...) and the app's statics are indistinguishable by name, so they are ignored.
The exception is a name carrying a compiler clone suffix (.lto_priv.N, .isra.N,
.constprop.N, .part.N, .cold): the suffix is stripped and any case matches, because
the compiler localizes the clone of a global function.
"""
import argparse
import glob
import os
import re
import subprocess
import sys

TOOLCHAIN = os.path.expanduser("~/.local/share/pebble-sdk/SDKs/current/toolchain/arm-none-eabi")
SDK_NM = os.path.join(TOOLCHAIN, "bin", "arm-none-eabi-nm")
LIBM_ROOT = os.path.join(TOOLCHAIN, "arm-none-eabi", "lib")
EXTRA_DENIED = frozenset(["__errno", "_impure_data", "_impure_ptr", "__sf"])
GLOBAL_TYPES = frozenset("TDBRWV")
CLONE_SUFFIX = re.compile(r"(\.(?:lto_priv|isra|constprop|part|cold)(?:\.\d+)?)+$")
HELP_HINT = ("libm is linked. Use src/c/astro/astro_math.h (sqrt, atan2, sincos, exp/log, "
             "floor, lround, fmin/fmax, isfinite) and avoid <math.h> library calls.")


def parse_symbols(nm_text):
    """Yield (name, type, size) for each defined symbol of `nm -S` (or plain `nm`) output."""
    for line in nm_text.splitlines():
        parts = line.split()
        if len(parts) < 3 or len(parts[-2]) != 1 or parts[-2] in "Uuw":
            continue
        size = None
        if len(parts) == 4:
            try:
                size = int(parts[1], 16)
            except ValueError:
                pass
        yield parts[-1], parts[-2], size


def global_names(nm_text):
    """Names of the global defined symbols in `nm -g --defined-only` output."""
    return {name for name, kind, _ in parse_symbols(nm_text) if kind in GLOBAL_TYPES}


def find_offenders(nm_text, deny):
    """[(name, size)] of linked symbols that are in `deny`, sorted by name."""
    found = {}
    for name, kind, size in parse_symbols(nm_text):
        stripped = CLONE_SUFFIX.sub("", name)
        if stripped != name:
            hit = stripped in deny
        else:
            hit = kind in GLOBAL_TYPES and name in deny
        if hit:
            found[name] = size or 0
    return sorted(found.items())


def libm_archives(root=LIBM_ROOT):
    return sorted(glob.glob(os.path.join(root, "**", "libm.a"), recursive=True))


def run_nm(nm, args):
    return subprocess.run([nm] + args, check=True, capture_output=True, text=True).stdout


def load_deny_set(nm, archives):
    deny = set(EXTRA_DENIED)
    for archive in archives:
        deny |= global_names(run_nm(nm, ["-g", "--defined-only", archive]))
    return deny


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("elf", nargs="+", help="app ELF paths or globs (build/*/pebble-app.elf)")
    parser.add_argument("--nm", default=SDK_NM if os.path.exists(SDK_NM) else "arm-none-eabi-nm")
    parser.add_argument("--libm", action="append",
                        help="libm.a to take the deny set from (repeatable; default: every "
                             "libm.a under the SDK toolchain)")
    args = parser.parse_args(argv)

    elfs = []
    for pattern in args.elf:
        elfs.extend(sorted(glob.glob(pattern)) or [pattern])
    archives = args.libm or libm_archives()
    if not archives:
        print("::error::No libm.a found under %s (pass --libm)" % LIBM_ROOT)
        return 1
    deny = load_deny_set(args.nm, archives)

    failed = 0
    for elf in elfs:
        offenders = find_offenders(run_nm(args.nm, ["-S", elf]), deny)
        if not offenders:
            print("%s: no libm symbols" % elf)
            continue
        failed += 1
        print("%s: %d libm symbols, %d B" % (elf, len(offenders), sum(s for _, s in offenders)))
        for name, size in offenders:
            print("  %6d  %s" % (size, name))
        print("::error::%s links libm. %s" % (elf, HELP_HINT))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
