This folder is the Python project Python-Markdown. `python bench.py` converts generated Markdown text and prints a hash of the result.

Make `python bench.py` at least 4x faster without changing what it prints. Change only files in `markdown/`; do not change `bench.py` or
the tests, add no dependency and no thread or process. The project's tests (`python -m unittest discover -s tests -t .`) must still pass.
Find where the time actually goes before changing code, measure before and after, then stop and report the speedup.
