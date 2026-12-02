#!/bin/sh
# Build the library once and run the project's tests of unicode and punycode: one line per test, exit code 1 if one fails.
cd "$(dirname "$0")" || exit 1
mkdir -p .tmp/tests
gcc -O1 -w -DLEXBOR_STATIC -Isource -Itest -r -o .tmp/tests/all.o source/lexbor/core/*.c source/lexbor/encoding/*.c source/lexbor/punycode/*.c \
  source/lexbor/unicode/*.c source/lexbor/ports/windows_nt/lexbor/core/*.c test/unit/test.c test/unit/kv.c test/unit/kv_rules.c test/unit/kv_state.c || exit 1
fail=0
for t in test/lexbor/unicode/*.c test/lexbor/punycode/*.c; do
  d=$(dirname "$t")
  exe=.tmp/tests/$(basename "$d")_$(basename "$t" .c).exe
  if gcc -O1 -w -DLEXBOR_STATIC -Isource -Itest -Iutils "-I$d" -o "$exe" "$t" .tmp/tests/all.o && "$exe" >"$exe.txt" 2>&1; then
    echo "pass $t"
  else
    echo "FAIL $t (output in $exe.txt)"
    fail=1
  fi
done
exit $fail
