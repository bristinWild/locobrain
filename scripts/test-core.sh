#!/usr/bin/env bash
# Build locobrain_core on its own and run its unit tests.
# Uses Nix for cmake and SQLCipher unless LOCOBRAIN_NO_NIX=1 (then the system's).
# Any failure (configure, build or test) exits non-zero: a failed build must
# never run an older test binary.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
build="$here/build/core-tests"

configure_and_run() {
  set -euo pipefail   # functions run in a fresh bash under nix shell: re-arm
  rm -f "$build/locobrain_core_tests"
  cmake -S "$here/core/lib/locobrain_core" -B "$build" -DLOCOBRAIN_CORE_TESTS=ON -DCMAKE_BUILD_TYPE=Debug "$@"
  cmake --build "$build" --parallel
  "$build/locobrain_core_tests"
}

if [[ "${LOCOBRAIN_NO_NIX:-0}" == "1" ]]; then
  configure_and_run
else
  # SQLCipher's headers (dev output), library (out output) and OpenSSL from nixpkgs.
  sqlite_dev="$(nix build --no-link --print-out-paths nixpkgs#sqlcipher.dev)"
  sqlite_out="$(nix build --no-link --print-out-paths nixpkgs#sqlcipher.out)"
  ssl_dev="$(nix build --no-link --print-out-paths nixpkgs#openssl.dev)"
  ssl_out="$(nix build --no-link --print-out-paths nixpkgs#openssl.out)"
  export -f configure_and_run; export here build
  nix shell nixpkgs#cmake --command bash -c \
    "set -euo pipefail; configure_and_run -DCMAKE_PREFIX_PATH='$sqlite_dev;$sqlite_out;$ssl_dev;$ssl_out'"
fi
