#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"

BUILD_DIR=build-direct-buffer-test \
BUNGEE_BYPASS=1 \
    "$repo_root/scripts/build-aurora.sh"

echo "Direct-buffer test firmware: $repo_root/firmware/build-direct-buffer-test/Karma.bin"
echo "This image plays the recorded buffer sequentially, loop-only, without Bungee or interpolation."
