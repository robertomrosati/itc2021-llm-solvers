#!/usr/bin/env bash
# Build the official RobinX validator (the program behind the ITC2021 online validator) from its
# public repository, at the commit used for every number in this repository, into
# validator/bin/RobinX at the root of this repository (ignored by git).
#
# RobinX is GPL v3 software by the ITC2021 organisers (https://github.com/Robin-X/RobinX); it is
# compiled and run as is. Needs git, make, a C++11 compiler and the Boost headers (Ubuntu:
# libboost-dev; conda: boost-cpp). Headers in a non-standard prefix can be passed with CPATH, e.g.
#   CPATH=$CONDA_PREFIX/include scripts/build_robinx.sh
set -euo pipefail

ROBINX_COMMIT=636951ec6450c1ebe5eb70713e24ec40de85e731   # 2026-05-11, "Enhance printing"
root="$(cd "$(dirname "$0")/.." && pwd)"
dir="$root/validator"
src="$dir/src"
mkdir -p "$dir/bin"

[ -d "$src/.git" ] || git clone --quiet https://github.com/Robin-X/RobinX "$src"
git -C "$src" checkout --quiet --force "$ROBINX_COMMIT"
git -C "$src" clean --quiet -fdx
# The repository also ships a prebuilt binary under the same name: remove it so that make always
# links a fresh one, then restore the tracked file.
rm -f "$src/RobinX"
if ! make -C "$src" -j"$(nproc 2>/dev/null || echo 2)" >"$dir/build.log" 2>&1; then
  tail -20 "$dir/build.log"
  echo "build failed; full log in $dir/build.log" >&2
  exit 1
fi
mv "$src/RobinX" "$dir/bin/RobinX"
git -C "$src" checkout --quiet -- RobinX
echo "commit=$ROBINX_COMMIT" > "$dir/bin/VERSION"
echo "built $dir/bin/RobinX at commit $ROBINX_COMMIT"
