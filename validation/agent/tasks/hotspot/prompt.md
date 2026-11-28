`scan.cpp` aggregates synthetic records. Build it with `g++ -O2 -o scan scan.cpp` and run `./scan`.

Make it at least 5x faster without changing its output (the printed line must stay byte-identical).
Edit `scan.cpp` in place; keep the same build command, no extra libraries or threads. Find where the
time actually goes before changing code, measure before and after, then stop and report the speedup.
