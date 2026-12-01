"""Convert generated Markdown text and print a hash of the result. python bench.py [size] [variant]"""
import hashlib
import sys

import markdown


def text(n, variant):
    if variant == "a":    # unclosed attribute definitions, as in upstream's test
        return "{@a=" * n
    if variant == "b":    # closed and unclosed ones mixed
        return "".join(("{@b=1}" if i % 3 == 0 else "{@a=") + f" word{i} " for i in range(n))
    if variant == "c":    # ordinary text
        return "\n\n".join(f"# T{i}\n\nSome *text* with `code` and [link](u{i}). {{@id=x{i}}}\n\n- a\n- b" for i in range(n))
    return "\n".join(f"line {i} }} {{@a}} {{@k{i}=v}} tail" for i in range(n))


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 700
    variants = sys.argv[2] if len(sys.argv) > 2 else "a"
    for v in variants:
        out = markdown.markdown(text(n, v), extensions=["legacy_attrs"])
        print(v, n, len(out), hashlib.sha256(out.encode()).hexdigest())


main()
