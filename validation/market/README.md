# wz against other measurement tools: plan, harness, raw data

Results and limits: [BENCHMARKS.md](../../BENCHMARKS.md#against-other-measurement-tools). No AI takes part.

| File | |
|---|---|
| `PLAN.md`, `plan.sha256` | The plan and the hashes of what ran, fixed before the first run |
| `market.py` | The harness |
| `ref.cpp` | The separate launcher the clocks are compared with |
| `workload_f.cpp`, `job_f.py` | The measured programs; their work is given in a file |
| `asv/` | The benchmark and configuration asv ran |
| `raw.jsonl` | All 2169 sessions; the first line is the harness hash and the start |
| `analyze.py` | The analysis of the plan. Last edited after the run, not in `plan.sha256` |
| `posthoc.py` | Wall time only, and peak memory: decided after the run |
| `extra.py`, `py_hot.py`, `sizes.txt` | Text length and hot functions, descriptive |
| `pilot.log` | One pair per program and tool before the run: seconds and errors only |
| `PLAN-linux.md` | The Linux plan, fixed before its run; its hash, `market.py`'s and `linux.py`'s are in the first line of `raw-linux.jsonl` |
| `linux.py`, `ref_linux.cpp`, `setup_linux.sh` | The Linux harness (paths, then `market.py`'s functions), its launcher, and the tools at the same versions |
| `raw-linux.jsonl`, `pilot-linux.log` | All 1749 Linux sessions, and its pilot |

```
python analyze.py
python posthoc.py
python analyze.py raw-linux.jsonl
python posthoc.py raw-linux.jsonl
```

**Changed for publication, because they held paths of one computer:** three strings in `market.py` now come from `MARKET_SCRATCH`, `MARKET_WZ030` and the script's folder, and the paths in `sizes.txt` are shown as `<scratch>` (the character counts are as measured). The rest is byte for byte as run, so `sha256sum -c plan.sha256` fails for `market.py` only; the hash of the original is `a6f1d81e…`.

Not included: the tools themselves (hyperfine 2.0.0 with its `scripts/welch_ttest.py`, pyperf 2.11.0, asv 0.6.6, py-spy 0.4.4) and the wz builds.
