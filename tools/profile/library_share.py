"""Where NARC's game thread spends its time, by code origin: the game's own
code (VIS Entertainment's "charlie"), its Xbox engine layer, and each Xbox
library statically linked into default.xbe.

    py -3 tools/profile/library_share.py <samples.json> <narc_recomp.map> [--top 40]

Samples come from tools/profile/sampler.py (profile_narc.ps1); the map is the
build's linker map. Only the game thread (the process's main thread) counts.
A sample in a generated function sub_XXXXXXXX is placed by its guest address;
a sample anywhere else in the exe is the runtime (kernel, GPU, audio
emulation called from the game thread); DLLs are listed by name. Samples are
self time: a library function's callers are not charged for it.

Library ranges: the XBE's own library sections (D3D, D3DX, XGRPH, DSOUND,
XMV, XPP) and two ranges inside .text found from the code itself (MSVC
links library objects after the game's, and their functions are not
16-byte aligned as the game's are):
  XAPI     0x0019E50C-0x001A97E0  (the only .text code calling kernel imports
                                   apart from the C runtime; \\Device\\Harddisk0,
                                   contentmeta.xbx, dashboard paths)
  C runtime 0x001CCDB5-0x001D7400 (LIBC/LIBCMT/LIBCP: std::string errors,
                                   RTTI, printf, _ftol2, memmove, strlen)
The engine layer (0x001A97E0-0x001CCDB5: HLA/LLA audio, XBX/XBXI renderer,
XMF/XBD loaders, CSE cutscene streaming) is the studio's code, not an XDK
library, but is listed apart because it is the part a port would replace.
"""
import argparse
import bisect
import json
import re
import sys
from collections import defaultdict

RANGES = [  # (lo, hi, origin), guest VAs
    (0x00011000, 0x0019E50C, "game"),
    (0x0019E50C, 0x001A97E0, "XAPI"),
    (0x001A97E0, 0x001CCDB5, "game engine layer (XBX/HLA)"),
    (0x001CCDB5, 0x001D7400, "C runtime (LIBC/LIBCP)"),
    (0x001D7400, 0x001FB5C0, "game"),
    (0x001FB5C0, 0x0022AA48, "D3D8"),
    (0x0022AA60, 0x0022F920, "D3DX8"),
    (0x0022F920, 0x00231E40, "XGRAPHICS"),
    (0x00231E40, 0x00265BEF, "DSOUND"),
    (0x00265C00, 0x0029BF77, "XMV"),
    (0x0029BF80, 0x002AFEEC, "XPP (USB/peripherals)"),
    (0x020E59A0, 0x020EE2D3, "DOLBY (DSP code)"),
]
LIBRARY = {"XAPI", "C runtime (LIBC/LIBCP)", "D3D8", "D3DX8", "XGRAPHICS", "DSOUND", "XMV",
           "XPP (USB/peripherals)", "DOLBY (DSP code)"}
KICKOFF_SPIN = 0x001FFD30   # D3D's wait for the GPU: not work the CPU does
# In a RECOMP_GUEST_BLOCK build KickOff's register polls are calls into the
# runtime's device dispatch, so the wait shows up there instead: counted
# with it. (A real register access elsewhere lands here too; on NARC's game
# thread that is a rounding error next to the polling.)
MMIO_WAIT = {"xbox_mmio_read", "_xbox_mmio_read", "xbox_aperture_host", "_xbox_aperture_host",
             "aperture_load", "_aperture_load", "xbox_OhciRoute", "_xbox_OhciRoute",
             "hc_for", "_hc_for", "nv2a_hook_mmio_route", "_nv2a_hook_mmio_route"}
PREFERRED = 0x140000000


def origin(va):
    for lo, hi, name in RANGES:
        if lo <= va < hi:
            return name
    return "other guest"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("samples")
    ap.add_argument("map")
    ap.add_argument("--top", type=int, default=40)
    ap.add_argument("--json", help="write the per-function table here")
    ap.add_argument("--waits", action="store_true", help="also print the game thread's waits by kind")
    a = ap.parse_args()

    data = json.load(open(a.samples))
    syms = []
    pat = re.compile(r"^\s*0001:[0-9a-fA-F]{8}\s+(\S+)\s+([0-9a-fA-F]{8,16})\s+(.*)$")
    preferred = PREFERRED
    for line in open(a.map, encoding="latin-1"):
        pm = re.search(r"Preferred load address is ([0-9a-fA-F]+)", line)
        if pm:
            preferred = int(pm.group(1), 16)   # 0x140000000 x64, 0x400000 x86
        m = pat.match(line)
        if m:
            rest = m.group(3).split()
            name = m.group(1)
            if name.startswith("_") and re.match(r"_(sub_|o_sub_|WinMain)", name):
                name = name[1:]   # x86 C decoration
            syms.append((int(m.group(2), 16) - preferred, name, rest[-1] if rest else "?"))
    syms.sort()
    rvas = [s[0] for s in syms]
    mods = data["modules"]
    exe = next(m for m in mods if m[0].lower() == "narc_recomp.exe")
    base, size = exe[1], exe[2]

    def sym(rip):
        i = bisect.bisect_right(rvas, rip - base) - 1
        return syms[i] if i >= 0 else (0, "?", "?")

    def module_of(rip):
        for name, b, s in mods:
            if b <= rip < b + s:
                return name
        return "<unknown>"

    # the game thread: started at the CRT entry
    main_tid = None
    for tid, start in data.get("starts", {}).items():
        if base <= start < base + size and re.search(r"WinMainCRTStartup|scrt_common_main", sym(start)[1]):
            main_tid = int(tid)
    if main_tid is None:
        raise SystemExit("no main thread in the samples")

    by_origin = defaultdict(int)
    by_func = defaultdict(int)
    total = spin = 0
    waits = defaultdict(int)        # --waits: the wait split by kind
    for tid, rip, cnt, cyc in data["samples"]:
        if tid != main_tid:
            continue
        total += cyc
        if base <= rip < base + size:
            _, name, obj = sym(rip)
            m = re.match(r"(?:o_)?sub_([0-9A-F]{8})$", name)
            if m:
                va = int(m.group(1), 16)
                if va == KICKOFF_SPIN:
                    spin += cyc
                    waits["KickOff spin (sub_%08X)" % va] += cyc
                    continue
                o = origin(va)
                by_origin[o] += cyc
                by_func[(o, name)] += cyc
            elif name in MMIO_WAIT:
                spin += cyc
                waits["device register polls (" + name + ")"] += cyc
            else:
                by_origin["runtime (kernel/GPU/audio emulation)"] += cyc
                by_func[("runtime", name + " (" + obj + ")")] += cyc
        else:
            mod = module_of(rip)
            if mod.lower() == "ntdll.dll":
                spin += cyc        # waits and yields
                waits["ntdll (kernel waits, sleeps, yields)"] += cyc
                continue
            by_origin["runtime DLLs (" + mod + ")" if mod.lower().startswith(("ucrt", "vcruntime"))
                      else "other DLLs"] += cyc
            by_func[("dll", mod)] += cyc
    work = total - spin
    if a.waits:
        print("game-thread waits (share of all its samples):")
        for k, v in sorted(waits.items(), key=lambda kv: -kv[1]):
            print("  %6.2f%%  %s" % (100.0 * v / max(total, 1), k))
    print("game thread: %.1f%% of its samples are waits (KickOff spin, ntdll); shares below are of "
          "the remaining work" % (100.0 * spin / total))
    print("game-thread work: %.1f Mcycles/s (divide by the frame rate for cycles per frame)"
          % (work / data["duration"] / 1e6))
    guest = sum(v for k, v in by_origin.items() if k in LIBRARY or k.startswith("game") or k == "other guest")
    lib = sum(v for k, v in by_origin.items() if k in LIBRARY)
    print("\n== by origin (share of game-thread work) ==")
    for k, v in sorted(by_origin.items(), key=lambda kv: -kv[1]):
        print("%6.2f%%  %s%s" % (100.0 * v / work, k, "  [Xbox library]" if k in LIBRARY else ""))
    print("\nXbox library code: %.1f%% of game-thread work, %.1f%% of the time in translated guest code"
          % (100.0 * lib / work, 100.0 * lib / guest))
    print("\n== top functions ==")
    for (o, n), v in sorted(by_func.items(), key=lambda kv: -kv[1])[:a.top]:
        print("%6.2f%%  %-40s %s" % (100.0 * v / work, n, o))
    if a.json:
        with open(a.json, "w") as fh:
            json.dump({"work_cycles": work, "duration": data["duration"], "by_origin": by_origin,
                       "functions": [[o, n, v] for (o, n), v in sorted(by_func.items(), key=lambda kv: -kv[1])]},
                      fh, indent=1)


if __name__ == "__main__":
    main()
