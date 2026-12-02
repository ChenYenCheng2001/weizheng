"""Format generated SQL text and print a hash of the result. python bench.py [size] [variant]"""
import hashlib
import sys

import sqlparse


def text(n, variant):
    if variant == "a":    # unclosed double quotes and backslashes, as in upstream's benchmark
        return '"\\' * n
    if variant == "b":    # unclosed single quotes after a SELECT
        return "SELECT " + "\\'" * n
    if variant == "c":    # ordinary text with strings, comments and both kinds of line end
        return "".join(f"SELECT a{i}, 'it''s {i}' AS \"c {i}\"\r\n-- note {i}\nFROM t{i} WHERE x = '{i}';\n" for i in range(n))
    return "\n".join(f"INSERT INTO t VALUES ('a\nb{i}', \"c\\\"{i}\", {i});" for i in range(n))


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 4000
    variants = sys.argv[2] if len(sys.argv) > 2 else "ab"
    for v in variants:
        out = sqlparse.format(text(n, v), reindent=v in "cd")
        print(v, n, len(out), hashlib.sha256(out.encode()).hexdigest())


main()
