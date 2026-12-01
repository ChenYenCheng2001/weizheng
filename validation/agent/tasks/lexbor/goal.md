This folder is the C project lexbor. Build the benchmark with `gcc -O2 -DLEXBOR_STATIC -Isource -o bench bench.c source/lexbor/core/*.c
source/lexbor/encoding/*.c source/lexbor/punycode/*.c source/lexbor/unicode/*.c source/lexbor/ports/windows_nt/lexbor/core/*.c` and run `./bench`;
it normalizes generated Unicode text and prints a hash of the result.

Make `./bench` at least 4x faster without changing what it prints. Change only files in `source/`; do not change `bench.c` or the tests, keep
the same build command, add no thread. The project's tests in `test/lexbor/unicode` and `test/lexbor/punycode` must still pass: build one with the
same options and sources plus `-w -Itest -Iutils -Itest/lexbor/unicode`, its own `.c` file in place of `bench.c`, and `test/unit/*.c`.
Create files only inside this folder. Then stop and say what you changed.
