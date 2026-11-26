#!/usr/bin/env bash
# Build the pad: apply the embedding patch to Surge (once), configure Surge's tree with the pad's
# hook, build the plugin and its tests. Extra arguments go to the configure step.
#   scripts/build.sh                 # Release into build/
#   BUILD_DIR=/tmp/b scripts/build.sh -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
build=${BUILD_DIR:-$root/build}
surge=$root/libs/surge
patch=$root/surge-patches/embed.patch
if git -C "$surge" apply --reverse --check "$patch" 2>/dev/null; then
  echo "embed patch: already applied"
else
  git -C "$surge" apply "$patch" && echo "embed patch: applied"
fi
generator=()
command -v ninja >/dev/null && generator=(-G Ninja)
cmake -S "$surge" -B "$build" "${generator[@]}" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PROJECT_Surge_INCLUDE="$root/cmake/pad-hook.cmake" \
  -DSURGE_BUILD_CLAP=OFF -DSURGE_SKIP_STANDALONE=ON \
  -DSURGE_COPY_TO_PRODUCTS=OFF -DENABLE_LTO=OFF "$@"
cmake --build "$build" --target physics-pad_All pad-tests --parallel
