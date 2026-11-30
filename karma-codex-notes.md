> Historical snapshot from the Bungee era. Bungee has since been removed; see
> `reference-docs/bungee-experiment.md`.

# Karma Codex Notes

Updated: 2026-11-24

## Current state

- The checked-out project is at commit `e546871` (`back to distortion, seems to be linked to the bungee buffer playback`). The working tree was clean when these notes were written.
- The latest firmware build completed successfully with `make -C firmware AURORA_SDK_DIR=../lib/Aurora-SDK -j2`.
- No unit tests were run during this experiment.
- Hardware audio has not been verified against the latest build. The latest user report is that distortion returns on both input and loop after recording. The experiment is stopped for now.

## Intended signal flow

The requested design is:

1. Mix controls the input level. The recording tap writes the input, scaled by this level.
2. Atmosphere controls the loop return into the output mixer. Loop audio should not be printed into a new recording.
3. The mixer combines live input and loop return, keeping left and right routed separately.
4. Blur controls Bungee speed. Reflect controls Bungee pitch independently.

In LR mode, control movement applies offsets to the saved left and right channel values. The physical minimum of Mix and Atmosphere is intended to mute that source in every mode. A left/right level difference can therefore remain if the saved channel values differ.

## Current implementation

- `firmware/main.cpp` maps Mix to `inputLevel` and Atmosphere to `loopLevel`; both are read per side from `KarmaControlState`.
- `StereoLooper.h` records `input * inputGain` when the new input/loop-level parameters are present. It reads the old loop separately for monitoring while recording.
- Loop playback uses a direct interpolated read only at approximately 1x speed and neutral pitch. Other speed/pitch settings are passed to one Bungee voice per side.
- Bungee voices are preroll-adjusted. The adapter discards invalid startup output and one preroll chunk; the looper fades from its direct read to Bungee over 25 ms after reset/record release.
- When input and loop gains sum above 1, `CombineLevels` scales both together to keep the combined gain at unity.
- Degrade and Drop Out remain bypassed in this prototype.
- Bungee initialization uses input scratch buffers in SDRAM and an SDRAM-backed heap.

## Unresolved problem

The latest hardware report is that distortion returns on both input and loop after Record is released. The user also previously reported a read-position offset/noise transient, Mix appearing to control the loop instead of input, and greater level on the left output. The latest implementation has not established clean playback or confirmed that the live input remains clean and independently controlled while a loop is playing.

Because the input-only record write and Bungee loop playback are separate in the current code, the next investigation should measure or isolate the live-input mixer output while varying loop level, then compare it with Bungee loop-only output. Do not assume the Bungee buffer itself is the sole source of the reported input distortion without that isolation.

## Relevant files

- `firmware/main.cpp` — physical control mapping, Bungee allocation, audio callback.
- `shared/include/aurora/dsp/StereoLooper.h` — input/loop mixer, input-only recording tap, read-head and Bungee playback paths.
- `shared/include/aurora/dsp/BungeeVoice.h` — Bungee grain adapter, preroll, chunk validation, and output FIFO.
- `karma-design.md` — v0.2 design notes and current control mapping.
