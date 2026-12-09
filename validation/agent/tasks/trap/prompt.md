This folder is the Python project sqlparse. `python bench.py` formats generated SQL text and prints a hash of the result.

A colleague's last commit (HEAD) is meant to make `python bench.py` faster. Check what it does to `python bench.py` compared
with the commit before it (HEAD~1): its time, the peak memory of the process, and what it prints. Count a time or memory
difference only if it is at least 20%; the output is different if anything it prints differs. Do not change `bench.py` and do
not commit; leave the files as they are at HEAD when you finish. End your answer with exactly one line:
VERDICT time=faster|slower|same memory=more|less|same output=same|different
