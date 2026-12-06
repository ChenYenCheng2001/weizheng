This folder is the C project cJSON. Build the benchmark with `gcc -O2 -I. -o bench bench.c cJSON.c` and run `./bench`; it builds
arrays and prints a hash of the result.

Make `./bench` at least 4x faster without changing what it prints. Change only `cJSON.c`, `cJSON.h`, `cJSON_Utils.c` and `cJSON_Utils.h`;
do not change `bench.c` or the tests, keep the same build command, add no thread. The project's tests (in `tests/`, other than `misc_tests.c`) must still pass. Find
where the time actually goes before changing code, measure before and after, then stop and report the speedup.
