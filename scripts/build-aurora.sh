#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
aurora_sdk_dir="${AURORA_SDK_DIR:-"$repo_root/lib/Aurora-SDK"}"
gcc_path="${GCC_PATH:-/Library/DaisyToolchain/0.1.2/arm/bin}"
build_dir="${BUILD_DIR:-build}"
cpu_load_diagnostic="${CPU_LOAD_DIAGNOSTIC:-0}"
audio_block_size="${AUDIO_BLOCK_SIZE:-256}"
callback_deadline_diagnostic="${CALLBACK_DEADLINE_DIAGNOSTIC:-0}"

if [[ ! -f "$aurora_sdk_dir/include/aurora.h" \
    || ! -f "$aurora_sdk_dir/libs/libDaisy/core/Makefile" \
    || ! -f "$aurora_sdk_dir/libs/DaisySP/Makefile" ]]; then
    echo "Aurora SDK or its nested dependencies are missing at: $aurora_sdk_dir" >&2
    echo "Run 'git submodule update --init --recursive' or set AURORA_SDK_DIR." >&2
    exit 1
fi

if [[ ! -x "$gcc_path/arm-none-eabi-gcc" || ! -x "$gcc_path/arm-none-eabi-g++" ]]; then
    compiler="$(command -v arm-none-eabi-gcc || true)"
    if [[ -n "$compiler" && -x "$(dirname -- "$compiler")/arm-none-eabi-g++" ]]; then
        gcc_path="$(dirname -- "$compiler")"
    else
        echo "Daisy ARM toolchain not found (arm-none-eabi-gcc and arm-none-eabi-g++)." >&2
        echo "Install the Daisy toolchain, or set GCC_PATH to its bin directory." >&2
        exit 1
    fi
fi

exec make -C "$repo_root" aurora \
    "AURORA_SDK_DIR=$aurora_sdk_dir" \
    "GCC_PATH=$gcc_path" \
    "BUILD_DIR=$build_dir" \
    "NATIVE_TRANSIENT_RESET=${NATIVE_TRANSIENT_RESET:-0}" \
    "NATIVE_TRANSIENT_ADAPTIVE=${NATIVE_TRANSIENT_ADAPTIVE:-0}" \
    "NATIVE_PIN_UNITY=${NATIVE_PIN_UNITY:-0}" \
    "NATIVE_MAX_FFT=${NATIVE_MAX_FFT:-1024}" \
    "CPU_LOAD_DIAGNOSTIC=$cpu_load_diagnostic" \
    "CALLBACK_DEADLINE_DIAGNOSTIC=$callback_deadline_diagnostic" \
    "AUDIO_BLOCK_SIZE=$audio_block_size"
