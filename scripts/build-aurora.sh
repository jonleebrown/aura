#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
aurora_sdk_dir="${AURORA_SDK_DIR:-"$repo_root/lib/Aurora-SDK"}"
gcc_path="${GCC_PATH:-/Library/DaisyToolchain/0.1.2/arm/bin}"
build_dir="${BUILD_DIR:-build}"
bungee_bypass="${BUNGEE_BYPASS:-0}"
cpu_load_diagnostic="${CPU_LOAD_DIAGNOSTIC:-0}"
audio_block_size="${AUDIO_BLOCK_SIZE:-96}"
bungee_knob_mapping="${BUNGEE_KNOB_MAPPING:-0}"
bungee_direct_monitor_during_recording="${BUNGEE_DIRECT_MONITOR_DURING_RECORDING:-0}"
bungee_stage_timing_diagnostic="${BUNGEE_STAGE_TIMING_DIAGNOSTIC:-0}"
bungee_stall_diagnostic="${BUNGEE_STALL_DIAGNOSTIC:-0}"
callback_deadline_diagnostic="${CALLBACK_DEADLINE_DIAGNOSTIC:-0}"
bungee_async_diagnostic="${BUNGEE_ASYNC_DIAGNOSTIC:-0}"
bungee_left_only_diagnostic="${BUNGEE_LEFT_ONLY_DIAGNOSTIC:-0}"
bungee_synthesis_hop_adjust="${BUNGEE_SYNTHESIS_HOP_ADJUST:--1}"
bungee_streaming_diagnostic="${BUNGEE_STREAMING_DIAGNOSTIC:-0}"
bungee_low_rate_diagnostic="${BUNGEE_LOW_RATE_DIAGNOSTIC:-0}"
bungee_low_rate_hz="${BUNGEE_LOW_RATE_HZ:-24000}"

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
    "BUNGEE_BYPASS=$bungee_bypass" \
    "CPU_LOAD_DIAGNOSTIC=$cpu_load_diagnostic" \
    "AUDIO_BLOCK_SIZE=$audio_block_size" \
    "BUNGEE_KNOB_MAPPING=$bungee_knob_mapping" \
    "BUNGEE_DIRECT_MONITOR_DURING_RECORDING=$bungee_direct_monitor_during_recording" \
    "BUNGEE_STAGE_TIMING_DIAGNOSTIC=$bungee_stage_timing_diagnostic" \
    "BUNGEE_STALL_DIAGNOSTIC=$bungee_stall_diagnostic" \
    "CALLBACK_DEADLINE_DIAGNOSTIC=$callback_deadline_diagnostic" \
    "BUNGEE_ASYNC_DIAGNOSTIC=$bungee_async_diagnostic" \
    "BUNGEE_LEFT_ONLY_DIAGNOSTIC=$bungee_left_only_diagnostic" \
    "BUNGEE_SYNTHESIS_HOP_ADJUST=$bungee_synthesis_hop_adjust" \
    "BUNGEE_STREAMING_DIAGNOSTIC=$bungee_streaming_diagnostic" \
    "BUNGEE_LOW_RATE_DIAGNOSTIC=$bungee_low_rate_diagnostic" \
    "BUNGEE_LOW_RATE_HZ=$bungee_low_rate_hz" \
    "BUNGEE_UNIT_PHASE=${BUNGEE_UNIT_PHASE:-0}" \
    "BUNGEE_FAST_ATAN2=${BUNGEE_FAST_ATAN2:-0}" \
    "BUNGEE_COMPACT_PARTIALS=${BUNGEE_COMPACT_PARTIALS:-0}" \
    "BUNGEE_CMSIS_FFT=${BUNGEE_CMSIS_FFT:-0}" \
    "BUNGEE_CMSIS_VECTORS=${BUNGEE_CMSIS_VECTORS:-0}" \
    "BUNGEE_INTERNAL_SCRATCH=${BUNGEE_INTERNAL_SCRATCH:-0}" \
    "BUNGEE_ALIGNED_GRAIN_COPY=${BUNGEE_ALIGNED_GRAIN_COPY:-0}" \
    "SHORT_LOOP_DIAGNOSTIC=${SHORT_LOOP_DIAGNOSTIC:-0}" \
    "INTERNAL_LOOP_DIAGNOSTIC=${INTERNAL_LOOP_DIAGNOSTIC:-0}" \
    "HIGH_SDRAM_LOOP_DIAGNOSTIC=${HIGH_SDRAM_LOOP_DIAGNOSTIC:-0}"
