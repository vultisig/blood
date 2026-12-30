#!/bin/sh
# All tests of pkg/ui, from the root of the checkout: `sh pkg/ui/test.sh [arguments for blood test]`.
# In four parts, for the memory that one program of them all takes. Then those tagged "timing", with
# nothing beside them: under the load of the others they would measure the machine.
set -u
list=$(mktemp -d) || exit 1
trap 'rm -rf "$list"' EXIT
find pkg/ui -name '*_tests.blood' | LC_ALL=C sort > "$list/all"
n=$(wc -l < "$list/all")
[ "$n" -gt 0 ] || { echo "test.sh: no tests here; run it from the root of the checkout" >&2; exit 1; }
split -l $(((n + 3) / 4)) "$list/all" "$list/part."
bad=0
for p in "$list"/part.*; do
    # One name to a line, none with a space.
    "${BLOOD:-blood}" test --skip-tag timing "$@" $(cat "$p") || bad=1
done
"${BLOOD:-blood}" test --tag timing "$@" $(xargs grep -l '@tag("timing"' < "$list/all") || bad=1
[ $bad = 0 ] && echo "test.sh: all passed" || echo "test.sh: something failed, see above"
exit $bad
