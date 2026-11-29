"""Attribute sampler.py output to functions/object files via the linker map.

Usage: py -3 attribute.py <samples.json> <exe.map>
Weights are thread cycles (each sample carries the cycles its thread used
since its previous sample).
"""
import bisect, json, re, sys
from collections import defaultdict

data = json.load(open(sys.argv[1]))
PREFERRED = 0x140000000

syms = []  # (rva, name, obj)
pat = re.compile(r"^\s*0001:[0-9a-fA-F]{8}\s+(\S+)\s+([0-9a-fA-F]{16})\s+(.*)$")
for line in open(sys.argv[2], encoding="latin-1"):
    m = pat.match(line)
    if not m:
        continue
    rest = m.group(3).split()
    obj = rest[-1] if rest else "?"
    syms.append((int(m.group(2), 16) - PREFERRED, m.group(1), obj))
syms.sort()
rvas = [s[0] for s in syms]

mods = data["modules"]
exe = next(m for m in mods if m[0].lower() == "narc_recomp.exe")
exe_base, exe_size = exe[1], exe[2]

def module_of(rip):
    for name, base, size in mods:
        if base <= rip < base + size:
            return name
    return "<unknown/jit>"

by_func = defaultdict(int); by_obj = defaultdict(int); by_mod = defaultdict(int)
by_thread = defaultdict(int); by_thread_cat = defaultdict(lambda: defaultdict(int))
total = 0
for tid, rip, cnt, cyc in data["samples"]:
    total += cyc
    by_thread[tid] += cyc
    if exe_base <= rip < exe_base + exe_size:
        rva = rip - exe_base
        i = bisect.bisect_right(rvas, rva) - 1
        name, obj = (syms[i][1], syms[i][2]) if i >= 0 else ("?", "?")
        obj = obj.split(":")[-1]
        by_func[(obj, name)] += cyc
        by_obj[obj] += cyc
        by_mod["narc_recomp.exe"] += cyc
        key = "exe:" + ("recomp_NNNN.obj" if re.match(r"recomp_\d{4}\.obj", obj) else obj)
    else:
        mod = module_of(rip)
        by_mod[mod] += cyc
        key = "dll:" + mod
    by_thread_cat[tid][key] += cyc

pct = lambda v: 100.0 * v / total
print(f"total weight {total:,} cycles ({total/data['duration']/1e9:.2f} G cycles/s across threads)\n")
print("== modules ==")
for k, v in sorted(by_mod.items(), key=lambda x: -x[1])[:12]:
    print(f"{pct(v):6.2f}%  {k}")
gen = sum(v for k, v in by_obj.items() if re.match(r"recomp_\d{4}\.obj", k))
print(f"\n== exe object files (generated recomp_NNNN.obj combined: {pct(gen):.2f}%) ==")
for k, v in sorted(by_obj.items(), key=lambda x: -x[1])[:25]:
    print(f"{pct(v):6.2f}%  {k}")
print("\n== top functions ==")
for (o, n), v in sorted(by_func.items(), key=lambda x: -x[1])[:45]:
    print(f"{pct(v):6.2f}%  {n:<45} {o}")
print("\n== nv2a_pb_exec.obj functions ==")
for (o, n), v in sorted(by_func.items(), key=lambda x: -x[1]):
    if o == "nv2a_pb_exec.obj" and pct(v) >= 0.05:
        print(f"{pct(v):6.2f}%  {n}")
print("\n== threads ==")
for tid, v in sorted(by_thread.items(), key=lambda x: -x[1])[:8]:
    top = sorted(by_thread_cat[tid].items(), key=lambda x: -x[1])[:4]
    print(f"{pct(v):6.2f}%  tid {tid}: " + ", ".join(f"{k} {100*c/v:.0f}%" for k, c in top))
