"""Windows: the heap probe (--deep alloc) against workloads with a known allocation. Skipped (77) without the probe.

native_heap.py WZ WORKLOAD"""
from pathlib import Path
import sys
import tempfile

from native_fidelity import MIB, Run, check, explicit, failures, in_range


def main():
    wz, work = (str(Path(p).resolve()) for p in sys.argv[1:3])
    if not (Path(wz).parent / "wz_heap.dll").exists() and not (Path(wz).parent.parent / "lib" / "wz" / "wz_heap.dll").exists():
        print("skip: wz_heap.dll was not built")
        raise SystemExit(77)
    with tempfile.TemporaryDirectory(prefix="wz_heap_") as tmp:
        db = str(Path(tmp) / "runs.db")

        r = Run(wz, db, [work, "mem", "64", "100"], ("--deep", "alloc"))
        in_range("64 MiB: live peak", r, "memory.alloc.live_peak", 64 * MIB, 66 * MIB)
        in_range("64 MiB: bytes", r, "memory.alloc.bytes", 64 * MIB, 70 * MIB)
        in_range("64 MiB: allocations", r, "memory.alloc.count", 1, 10000)
        in_range("64 MiB: the block is freed", r, "memory.alloc.leaked", 0, 4 * MIB)

        r = Run(wz, db, [work, "mem", "16", "100"], ("--deep", "alloc"))
        in_range("16 MiB: live peak", r, "memory.alloc.live_peak", 16 * MIB, 18 * MIB)

        r = Run(wz, db, [work, "mem", "16", "100"])
        explicit("off unless asked", r, "memory.alloc.count", ("not_collected",))
    if failures:
        raise SystemExit(f"{len(failures)} failed: {failures}")


if __name__ == "__main__":
    main()
