#!/bin/sh
# The toolkit in a program that people get, without the switches of tests and measurements.
#   sh pkg/ui/release.sh set DIR      DIR is the copy of pkg/ui that the release is built from: its C and
#                                     Objective-C get -DUI_RELEASE. Not for a checkout, and once is enough.
#   sh pkg/ui/release.sh check FILE.. fails when a finished program, or a library, still has one of their names.
# Android's and the iPhone's hosts are compiled by the app's own build: it passes -DUI_RELEASE itself.
set -eu
names='BLOOD_UI_FRAMES BLOOD_UI_TEST_PASTEBOARD BLOOD_UI_HEADLESS_SCRIPT BLOOD_UI_METAL_TRACE BLOOD_UI_START BLOOD_UI_D3D12_DEBUG --headless-render --headless-daemon'
case "${1:-}" in
set)
    p="${2:?release.sh set DIR}/package.blood"
    [ "$(grep -c 'c_flags: \["-std=c23"' "$p")" = 3 ] || { echo "release.sh: $p is not as expected" >&2; exit 1; }
    grep -q 'DUI_RELEASE' "$p" && exit 0
    sed 's/c_flags: \["-std=c23"/c_flags: ["-std=c23", "-DUI_RELEASE"/' "$p" > "$p.new"
    mv "$p.new" "$p"
    [ "$(grep -c '"-DUI_RELEASE"' "$p")" = 3 ] ;;
check)
    shift
    [ $# -gt 0 ] || { echo "release.sh check FILE.." >&2; exit 1; }
    bad=0
    for f; do
        [ -s "$f" ] || { echo "release.sh: no $f" >&2; exit 1; }
        for n in $names; do
            # Windows has them two bytes to a letter: without the zeros they read the same.
            if LC_ALL=C tr -d '\000' < "$f" | LC_ALL=C grep -aqF -e "$n"; then echo "$f: $n"; bad=1; fi
        done
    done
    exit $bad ;;
*) echo "release.sh set DIR | check FILE.." >&2; exit 1 ;;
esac
