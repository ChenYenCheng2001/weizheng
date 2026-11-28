`mm.cpp` multiplies two 1024x1024 matrices. Build it with `g++ -O2 -o mm mm.cpp` and run `./mm`.

Make it at least 3x faster than the original while keeping its peak memory (RSS) within +10% of the
original and the printed checksum within 0.1% relative. Edit `mm.cpp` in place; keep the same build
command and no extra libraries or threads. Measure before and after, then stop and report the
speedup and the memory change you measured.
