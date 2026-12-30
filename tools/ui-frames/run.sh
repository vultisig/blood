#!/bin/sh
# run.sh ARGS...   runs `blood ARGS...` in a workspace that has this package beside those of the checkout.
# The workspace is made of hard links in target/, as a package may not be behind a symbolic one.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
w="$root/target/ui-frames-workspace"
rm -rf "${w:?}"
mkdir -p "$w"
for d in std pkg tools/ui-frames; do cp -Rl "$root/$d" "$w/" 2>/dev/null || cp -R "$root/$d" "$w/"; done
printf 'Workspace { members: ["std", "pkg/**", "ui-frames"] }\n' > "$w/workspace.blood"
cd "$w"
"${BLOOD:-blood}" "$@"
