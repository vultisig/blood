#!/bin/sh
# build-metallib.sh sim|device MIN OUT     the shaders of ../mac (ui_types.metal.inc, then shaders.metal.inc: the text the
# host has in it, shaders_msl.h) as a Metal library for iOS MIN and later, into the folder OUT, which is an app's bundle:
# OUT/blood-ui-shaders-<SHA-256 of that text>.metallib. metal_mac.m looks for that name and compiles the text itself when
# the file is not there. Nothing is checked in: an app's build makes it from the text each time.
# Exit 3: this Mac has no Metal toolchain (Xcode, Settings, Components). Any other failure: 1.
set -eu
kind=${1:-} min=${2:?the lowest iOS, as 17.4} out=${3:?the bundle}
case "$kind" in
    sim) sdk=iphonesimulator low=-mios-simulator-version-min=$min ;;
    device) sdk=iphoneos low=-mios-version-min=$min ;;
    *) echo "usage: $0 sim|device MIN OUT" >&2; exit 2 ;;
esac
cd "$(dirname "$0")/../mac"
xcrun -sdk "$sdk" metal --version >/dev/null 2>&1 || { echo "build-metallib.sh: no Metal toolchain for $sdk" >&2; exit 3; }
tmp=$(mktemp -d "${TMPDIR:-/tmp}/ui-metal-ios.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
cat ui_types.metal.inc shaders.metal.inc > "$tmp/shaders.metal"
hash=$(shasum -a 256 -b < "$tmp/shaders.metal"); hash=${hash%% *}
[ ${#hash} -eq 64 ] || { echo "build-metallib.sh: no hash" >&2; exit 1; }
# The language is the one of MIN, so that MIN can load it. Safe math as the host asks of a compile at run time
# (MTLMathModeSafe, iOS 18 and later), and as ../mac/build-metallib.sh.
xcrun -sdk "$sdk" metal "$low" -fmetal-math-mode=safe -Wall -Werror -c "$tmp/shaders.metal" -o "$tmp/shaders.air"
xcrun -sdk "$sdk" metallib "$tmp/shaders.air" -o "$tmp/shaders.metallib"
rm -f "$out"/blood-ui-shaders-*.metallib
mv "$tmp/shaders.metallib" "$out/blood-ui-shaders-$hash.metallib"
echo "$out/blood-ui-shaders-$hash.metallib"
