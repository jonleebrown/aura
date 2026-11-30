# Bungee on the Daisy: experiment notes

The firmware originally played loops through
[Bungee](https://github.com/bungee-audio-stretch/bungee) (MPL-2.0), a granular
phase-vocoder time stretcher. Bungee and its adapter were removed in favour of
the native CMSIS-FFT vocoder. This file keeps what was learned. To revisit the
experiment, use the upstream repository at commit `61f52bf` and apply
[`bungee-daisy-experiments.patch`](./bungee-daisy-experiments.patch), which holds
all local changes made to the submodule (including the CMSIS FFT backend,
fast-phase helpers and the memory fixes below). The Aura-side adapter and
diagnostic flags are in this repository's history before the removal.

## Why it was dropped

- Stereo Bungee at 48 kHz overloaded the 256-frame (about 5.33 ms) audio
  callback on the Cortex-M7. A 24 kHz low-rate path with its own resampling
  filter reduced load but cost bandwidth and added its own artifacts.
- Hop adjustment `-1` ran but overloaded the callback; `0` and `+1` builds
  stopped during left-voice initialization and never reached audio startup.
  A build that bypassed Bungee entirely ran clean with no overruns.
- The native vocoder has no Eigen, PFFFT or heap use and fits DTCM at 1024/256,
  so it became the only engine.

## Findings worth keeping

- **Scalar math on the M7.** Eigen and PFFFT have no SIMD on this core;
  `EIGEN_DONT_VECTORIZE` / `PFFFT_SIMD_DISABLE` builds are scalar. Host timings
  of the scalar build are comparative only and do not predict M7 speed.
- **CMSIS real FFT works and is the one optimisation that carried over.**
  `arm_rfft_fast_f32` with the CMSIS twiddle and bit-reverse tables, wrapped in
  `shared/src/CmsisFft.c`. The stock `arm_bitreversal_32` assumes aligned 64-bit
  access; `shared/src/CmsisBitReverse.c` is an alignment-safe replacement.
- **Heap overflow in `Partials::enumerate`.** It writes `energy[n]` and
  `energy[n+1]` with `n` possibly equal to the bin count. When
  `EIGEN_DEFAULT_ALIGN_BYTES` is zero (scalar M7) `Fourier::resize` sized the
  array to the bin count only. Reproduced with ASan on the host. The patch adds
  two entries and explicit sentinel writes.
- **Uninitialised grain state.** Bungee rotates grain objects, and after a pitch
  change the current grain can have more valid bins than the previous one;
  `Synthesis::Temporal` then read uninitialised `phase`/`rotation` entries.
- **`-fwrapv` is required.** `Phase.h` relies on wraparound; UBSan reports signed
  overflow in `Stretch.h` without it. Apple Clang was excluded by the upstream
  CMake generator expression and the custom firmware build lacked the flag.
- **Opt-in scalar experiments** (`BUNGEE_UNIT_PHASE`, `BUNGEE_FAST_ATAN2`,
  `BUNGEE_COMPACT_PARTIALS`, `BUNGEE_CMSIS_VECTORS`): atan2 approximation and
  CMSIS vector helpers were implemented; no conclusive on-device result was
  recorded for them. The CMSIS vector helpers must respect Eigen strides, aliasing and
  in-place semantics, and add memory passes that can cancel the gain.
- **Memory placement.** Moving the adapter's input scratch to RAM_D2 does not
  move Bungee's Eigen heap, FFT scratch or window tables. With Bungee, DTCM was
  about 116 of 128 KiB used, so moving the stretcher there was not feasible
  without careful allocator and linker work. ITCM needs explicit load/run
  addresses and startup copying.
- **Fixed-point SIMD** only pays at real integer I/O boundaries; the pipeline is
  float end to end, so converting would likely cost more than it saves.
- **Diagnostics that proved useful** and live on in the native build:
  `CPU_LOAD_DIAGNOSTIC` (overrun and average-load LEDs) and the bounded
  `CALLBACK_DEADLINE_DIAGNOSTIC` measurement window. Per-stage timing, stall
  watchdog LEDs and the PendSV background worker were Bungee-specific and were
  removed with it.
- **Design lessons that applied to the native engine too:** exact unity must be
  an identity; tiny speed or pitch errors cost phase coherence; moving the
  read window under the vocoder causes warble (the window hold-off); a
  write-cursor kept in `float` lost precision and caused crackles (the
  recording cursor is in sample units).
