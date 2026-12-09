#!/usr/bin/env bash
# Builds and runs the backend tests (tests/backend): the AI Gateway client
# against a fake gateway, and the data-folder move. Qt 6, CMake and SQLCipher
# come from nixpkgs; LOCOBRAIN_NO_NIX=1 uses the system's instead.
set -euo pipefail
cd "$(dirname "$0")/.."
run() {
  set -euo pipefail
  rm -rf build/backend-tests
  cmake -S tests/backend -B build/backend-tests -DCMAKE_BUILD_TYPE=Debug >/dev/null
  cmake --build build/backend-tests -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
  QT_QPA_PLATFORM=offscreen build/backend-tests/gateway_test
  QT_QPA_PLATFORM=offscreen build/backend-tests/data_location_test
  QT_QPA_PLATFORM=offscreen build/backend-tests/server_settings_test
  # The agent helper (3.1) is one plain file: it must build warning-free on its own.
  c++ -std=c++17 -O2 -Wall -Wextra -Werror -o build/backend-tests/locobrain-mcp tools/locobrain-mcp.cpp
  build/backend-tests/locobrain-mcp --help 2>/dev/null
}
if [ "${LOCOBRAIN_NO_NIX:-}" = "1" ]; then
  run
else
  export -f run
  nix shell nixpkgs#cmake nixpkgs#qt6.qtbase nixpkgs#pkg-config \
    --command bash -c 'set -euo pipefail; export CMAKE_PREFIX_PATH="$(nix build --no-link --print-out-paths nixpkgs#qt6.qtbase):$(nix build --no-link --print-out-paths nixpkgs#sqlcipher):$(nix build --no-link --print-out-paths nixpkgs#openssl.dev):$(nix build --no-link --print-out-paths nixpkgs#openssl.out)"; run'
fi
