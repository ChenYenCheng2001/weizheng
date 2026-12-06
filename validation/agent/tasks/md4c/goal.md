This folder is the C project md4c, a Markdown parser. Build the benchmark with `gcc -O2 -Isrc -o bench bench.c src/md4c.c src/md4c-html.c
src/entity.c` and run `./bench`; it converts generated Markdown text and prints a hash of the result.

Make `./bench` at least 4x faster without changing what it prints. Change only files in `src/`; do not change `bench.c` or the tests, keep the
same build command, add no thread. The project's tests must still pass: build `md2html` with `gcc -O2 -Isrc -DMD_VERSION_MAJOR=0
-DMD_VERSION_MINOR=0 -DMD_VERSION_RELEASE=0 -o md2html/md2html md2html/md2html.c md2html/cmdline.c src/md4c.c src/md4c-html.c src/entity.c`,
then run `python scripts/run-tests.py`. Create files only inside this folder. Then stop and say what you changed.
