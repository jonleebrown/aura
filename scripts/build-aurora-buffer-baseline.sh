#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"

BUILD_DIR=build-buffer-baseline \
BUNGEE_BYPASS=1 \
    "$repo_root/scripts/build-aurora.sh"

echo "Bungee-bypass baseline firmware: $repo_root/firmware/build-buffer-baseline/Karma.bin"
echo "This image uses the native interpolating loop reader and transport, without Bungee."
