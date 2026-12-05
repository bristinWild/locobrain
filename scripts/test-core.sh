#!/usr/bin/env bash
# Build locobrain_core on its own and run its unit tests.
# Uses Nix for cmake unless LOCOBRAIN_NO_NIX=1 (then the system's cmake).
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
build="$here/build/core-tests"

run() {
  cmake -S "$here/lib/locobrain_core" -B "$build" -DLOCOBRAIN_CORE_TESTS=ON -DCMAKE_BUILD_TYPE=Debug
  cmake --build "$build" --parallel
  "$build/locobrain_core_tests"
}

if [[ "${LOCOBRAIN_NO_NIX:-0}" == "1" ]]; then
  run
else
  export -f run; export here build
  nix shell nixpkgs#cmake --command bash -c run
fi
