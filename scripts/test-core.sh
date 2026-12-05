#!/usr/bin/env bash
# Build locobrain_core on its own and run its unit tests.
# Uses Nix for cmake and SQLite unless LOCOBRAIN_NO_NIX=1 (then the system's).
# Any failure (configure, build or test) exits non-zero: a failed build must
# never run an older test binary.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
build="$here/build/core-tests"

configure_and_run() {
  set -euo pipefail   # functions run in a fresh bash under nix shell: re-arm
  rm -f "$build/locobrain_core_tests"
  cmake -S "$here/lib/locobrain_core" -B "$build" -DLOCOBRAIN_CORE_TESTS=ON -DCMAKE_BUILD_TYPE=Debug "$@"
  cmake --build "$build" --parallel
  "$build/locobrain_core_tests"
}

if [[ "${LOCOBRAIN_NO_NIX:-0}" == "1" ]]; then
  configure_and_run
else
  # SQLite's headers (dev output) and library (out output) from nixpkgs.
  sqlite_dev="$(nix build --no-link --print-out-paths nixpkgs#sqlite.dev)"
  sqlite_out="$(nix build --no-link --print-out-paths nixpkgs#sqlite.out)"
  export -f configure_and_run; export here build
  nix shell nixpkgs#cmake --command bash -c \
    "set -euo pipefail; configure_and_run -DCMAKE_PREFIX_PATH='$sqlite_dev;$sqlite_out'"
fi
