#!/usr/bin/env bash
# Builds the solver in solver/build (Release). Reconfigures every time so that the binary
# carries the current git commit (with "-dirty" if solver/ has uncommitted changes).
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cmake -S "$root/solver" -B "$root/solver/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$root/solver/build" -j"$(nproc)" "$@"
