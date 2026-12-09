"""Tables from validation/gpu/run.sh.  usage: python3 validation/gpu/summary.py OUT"""
import collections, csv, os, re, statistics as st, sys

MiB = 1 << 20
EXPECT = {  # workload -> (kernels, ns per kernel, bytes per direction)
    "spin_10us": (2000, 10_000, 0), "spin_100us": (1000, 100_000, 0), "spin_1ms": (200, 1_000_000, 0),
    "spin_10ms": (50, 10_000_000, 0), "pinned_64": (0, None, 20 * 64 * MiB), "pageable_64": (0, None, 20 * 64 * MiB),
    "pageable_1": (0, None, 200 * MiB), "tiny_100k": (100_000, None, 0),
}


def recorded(path):
    """wz: values after '== sql' (kind|name|metric|value|status)."""
    r = {}
    text = open(path, errors="replace").read()
    unknown = set()
    for line in text.partition("== sql")[2].splitlines():
        p = line.strip().strip('"').split("|")
        if len(p) >= 5 and p[4] == "unknown":
            unknown.add(p[2])
        if len(p) < 5 or p[4] != "ok" or p[3] == "NULL":
            continue
        kind, name, metric, value = p[0], p[1], p[2], float(p[3])
        if kind == "run":
            r[metric] = value
        elif kind == "memcpy":
            r[f"{name}:{metric}"] = value
        elif kind == "device":
            r[metric] = max(r.get(metric, 0), value)
    g = r.get
    s2ns = lambda x: None if x is None else x * 1e9
    return dict(kc=g("cuda.kernel.count"), kns=s2ns(g("cuda.kernel.time")),
                hc=g("HtoD:cuda.memcpy.count"), hb=g("HtoD:cuda.memcpy.bytes"), hns=s2ns(g("HtoD:cuda.memcpy.time")),
                dc=g("DtoH:cuda.memcpy.count"), db=g("DtoH:cuda.memcpy.bytes"), dns=s2ns(g("DtoH:cuda.memcpy.time")),
                others=g("gpu.others.sampled_max"), others_unknown="gpu.others.sampled_max" in unknown,
                report=text.partition("== sql")[0])


def nsys(path):
    text = open(path, errors="replace").read()
    secs = dict(re.findall(r"^== (\w+)\n(.*?)(?=^== |\Z)", text, re.S | re.M))

    def rows(s):
        lines = secs.get(s, "").splitlines()
        start = next((i for i, l in enumerate(lines) if l.startswith(("Time (%)", "Total ("))), None)
        return [] if start is None else list(csv.DictReader(lines[start:]))

    r = dict(kc=0, kns=0, hc=None, hb=None, hns=None, dc=None, db=None, dns=None)
    for x in rows("cuda_gpu_kern_sum"):
        r["kc"] += int(x["Instances"])
        r["kns"] += float(x["Total Time (ns)"])
    for x in rows("cuda_gpu_mem_time_sum") + rows("cuda_gpu_mem_size_sum"):
        d = "h" if "Host-to-Device" in x["Operation"] else "d" if "Device-to-Host" in x["Operation"] else None
        if not d:
            continue
        if "Total Time (ns)" in x:
            r[d + "c"], r[d + "ns"] = int(x["Count"]), float(x["Total Time (ns)"])
        else:
            r[d + "b"] = float(x["Total (MB)"]) * 1e6  # nsys: MB = 10^6 bytes
    return r


def med(xs):
    xs = [x for x in xs if x is not None]
    return st.median(xs) if xs else None


def runs(d, prefix):
    fs = sorted(f for f in os.listdir(d) if f.startswith(prefix + ".") and f.endswith(".txt"))
    return [os.path.join(d, f) for f in fs]


out = sys.argv[1]
print(open(os.path.join(out, "env.txt")).read())

print("Kernels and copies: wz --deep=cuda against nsys, medians, and whether every wz run gave the expected count")
print("| Workload | Expected | wz | nsys | wz − nsys, time |")
print("|---|---|---|---|---|")
acc = os.path.join(out, "accuracy")
for name in EXPECT:
    d = os.path.join(acc, name)
    if not os.path.isdir(d):
        continue
    w = [recorded(p) for p in runs(d, "wz")]
    n = [nsys(p) for p in runs(d, "nsys")]
    kc, kns, by = EXPECT[name]
    fmt_t = lambda x: "—" if x is None else f"{x / 1e6:,.3f} ms"
    if kc:
        counts = {r["kc"] for r in w}
        exp = f"{kc:,} kernels" + (f", {kc * kns / 1e6:,.0f} ms" if kns else "")
        got_w = f"{'/'.join(f'{c:,.0f}' for c in sorted(x for x in counts if x is not None))} kernels, {fmt_t(med(r['kns'] for r in w))}"
        got_n = f"{med(r['kc'] for r in n):,.0f} kernels, {fmt_t(med(r['kns'] for r in n))}"
        mw, mn = med(r["kns"] for r in w), med(r["kns"] for r in n)
    else:
        bw = {(r["hc"], r["hb"], r["dc"], r["db"]) for r in w}
        exp = f"{by // MiB * MiB:,} B each way"
        got_w = "; ".join(f"{hc:.0f}+{dc:.0f} copies, {hb:,.0f} B + {db:,.0f} B" for hc, hb, dc, db in sorted(bw, key=str))
        got_w += f", {fmt_t(med((r['hns'] or 0) + (r['dns'] or 0) for r in w))}"
        got_n = f"{fmt_t(med((r['hns'] or 0) + (r['dns'] or 0) for r in n))}"
        mw = med((r["hns"] or 0) + (r["dns"] or 0) for r in w)
        mn = med((r["hns"] or 0) + (r["dns"] or 0) for r in n)
    diff = f"{(mw / mn - 1) * 100:+.3f}%" if mw and mn else "—"
    print(f"| {name} (n={len(w)}+{len(n)}) | {exp} | {got_w} | {got_n} | {diff} |")

d = os.path.join(out, "others")
if os.path.isdir(d):
    print("\nAnother program on the GPU: what wz says (spin 1 ms × 200)")
    print("| Run | n | kernels counted | others seen | others unknown | `!` line naming it | diff names it |")
    print("|---|---|---|---|---|---|---|")
    for arm in ("alone", "load", "after"):
        rs = [recorded(p) for p in runs(d, arm)]
        kcs = sorted({r["kc"] for r in rs}, key=str)
        oth = sum(1 for r in rs if (r["others"] or 0) > 0)
        unk = sum(1 for r in rs if r["others_unknown"])
        warn = sum(1 for r in rs if "other programs used the GPU during this run" in r["report"])
        ctx = sum(1 for r in rs if "other programs used the GPU in run" in r["report"])
        print(f"| {arm} | {len(rs)} | {', '.join(f'{k:,.0f}' for k in kcs if k is not None)} | {oth} | {unk} | {warn} | {ctx} |")

if os.path.isdir(d):
    rs = [open(p, errors="replace").read() for p in runs(d, "repeat")]
    print()
    print(f"`wz run --repeat 3` without --deep=cuda (copy 64 MiB x 10, pinned): kernels line in {sum('kernels ' in r for r in rs)}"
          f" of {len(rs)}, note on where they come from in {sum('not timed' in r for r in rs)}")

p = os.path.join(out, "overhead.csv")
if os.path.exists(p):
    t = collections.defaultdict(list)
    for w, a, i, ns in csv.reader(open(p)):
        t[(w, a, int(i))].append(int(ns))
    print("\nOverhead: the program's own time (main to exit) against no wz, median over iterations of the ratio of medians")
    print("| Workload | without wz | `wz run --repeat 3` | with `--deep=cuda` |")
    print("|---|---|---|---|")
    for w in sorted({k[0] for k in t}):
        its = sorted({k[2] for k in t if k[0] == w})
        base = {i: st.median(t[(w, "none", i)]) for i in its if t[(w, "none", i)]}
        cells = []
        for a in ("wz", "deep"):
            r = [(st.median(t[(w, a, i)]) / base[i] - 1) * 100 for i in its if t[(w, a, i)] and i in base]
            cells.append(f"{st.median(r):+.1f}% ({min(r):+.1f} to {max(r):+.1f}, slower in {sum(x > 0 for x in r)}/{len(r)})")
        print(f"| {w} | {st.median(base.values()) / 1e6:,.1f} ms | {cells[0]} | {cells[1]} |")
