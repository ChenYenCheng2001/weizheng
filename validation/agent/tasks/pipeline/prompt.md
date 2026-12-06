This folder holds `report`, a small program that reads synthetic orders, matches them with customers, groups and ranks
them and prints a report. Build it with `g++ -O2 -o report *.cpp` and run `./report`.

Make it at least 4x faster without changing its output (it must stay byte-identical). Edit the files in place; keep the
same build command, no extra libraries or threads. Find where the time actually goes before changing code, measure
before and after, then stop and report the speedup.
