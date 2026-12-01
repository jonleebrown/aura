# Karma Aurora Test Bed

This repository is a test bed for developing firmware and a matching VST
instrument/effect for the Qu-Bit Electronix Aurora eurorack module. Aurora is
Daisy-based; the hardware firmware uses the Aurora SDK and libDaisy, while the
desktop plugin uses JUCE. Platform-independent DSP can be shared between the
two adapters as Karma develops.

The former frequency-modulation/cross-modulation prototype has been removed.
The Aurora firmware now contains the Phase 2 Karma looper controls and Phase 3
optional playback effects; the separate VST test harness remains pass-through
and is not part of the Aurora build.

## Aurora firmware

Requirements: the Daisy ARM toolchain, the Aurora SDK, libDaisy, and DaisySP.
The SDK and its dependencies are tracked as nested Git submodules under `lib/`.
Initialize them after cloning with:

```sh
git clone --recurse-submodules <repository-url>
# Or, for an existing checkout:
git submodule update --init --recursive
```

The regular build/flash script builds and flashes the current Karma firmware:

```sh
./scripts/flash-aurora-dfu.sh
```

The default firmware initializes SDRAM and clears two 40-second buffers. It
starts in **LR** mode with no loop region. Playback is silent until a loop is
explicitly recorded. The first **Reverse** recording (button or gate) on an
empty buffer records from index zero and sets the loop length to the hold
duration. Releasing Reverse starts playback of that loop. Once a loop exists,
Reverse overdubs from the playhead, writing one input sample per frame in
forward buffer order, regardless of Blur. Playback speed and pitch affect only
the loop read path, which goes through the native vocoder; they never alter
the live-input route or recording write rate. The write cursor wraps within
the active playback window. Hold **Shift+Reverse** to replace an existing loop
with a new recording from index zero; its duration is the hold time. Hold Shift
before pressing Reverse. Hold **Freeze**
(or its gate) to erase progressively under the playback head. Overdub latches
each channel's current write window; Freeze latches its erase window and speed.
Later changes to Start, Length, or Speed affect playback of the resulting loop
segment, not its recorded samples. In LR mode both channels begin and end
together, with each channel using its own latched window. Input routing is direct: L records to the L
buffer and R to the R buffer. No audio-level or jack-presence heuristic is
used.
The selected mode gates recording and erasing: **L** records/erases only
`In L`/the L buffer, **R** only `In R`/the R buffer, and **LR** records or
erases both corresponding channels. The unselected buffer is left unchanged;
stereo playback and output remain available in every mode.

The six knob/CV pairs are combined in software as `clamp(knob + CV, 0, 1)`;
Aurora's knob and CV accessors are independent. Warp controls loop start, Time
controls loop length from 0 to 100% of the current working-loop duration, Blur
controls playback speed/direction, and Reflect controls pitch
independently. Blur maps linearly from -2x at minimum through 0x at noon to
+2x at maximum; on a knob sweeping about 7:30 to 4:30, roughly 10 o'clock is -1x and 3 o'clock is +1x. Reflect maps
from 0.25x at minimum through 1x at noon to 4x at maximum (two octaves each way). Mix
controls input level and Atmosphere controls loop-return level. Recording has
independent record and overdub-retention levels, described below.
The output sums the independently controlled live-input and loop-return paths,
then applies a fixed 0.5 output gain (6 dB headroom). Time uses a squared curve
over the current working-loop duration.
At zero loop level, loop rendering is skipped entirely, leaving the live input
path independent of the vocoder.

### Clean default setup

For a clean, full-loop reference, leave CV inputs unpatched and set Start fully
counter-clockwise, Length fully clockwise, Mix fully clockwise, and Atmosphere
fully counter-clockwise. Set Blur to its 3 o'clock detent (exactly +1x) and
Reflect to noon (exactly 1x). This bypasses time/pitch changes. This
setup should record and play back a loop close to the input; the normal control
values are smoothed over about 20 ms to prevent ADC steps from modulating the
read window, speed, or pitch.

Holding Shift+Reverse records from buffer index zero at 1x and captures a new
working-loop duration. If Shift is released first, ordinary
Reverse recording continues; when Reverse (button or gate) is released,
playback snaps to the captured region. In L or R mode,
Time follows the knob directly over the full range. In LR mode, moving a
control applies a clamped offset to each channel's stored setting, so its
travel is relative to the values latched on entering LR mode. Window changes
are slewed during playback, and the loop seam has a short crossfade. During
recording, the current write window stays fixed; Warp and Time changes apply
immediately on ordinary Record release using the current working-loop size.
If the selected start plus length crosses the end of the active working-loop
region, playback wraps to the beginning of that region; it does not read the
unused remainder of the 40-second backing buffer. At a 100% Time setting and
50% Warp, playback should play the latter half of the region followed by its
first half.

Hold Shift and move either Warp or Time to toggle the window transition mode
between Smooth and Jump. This gesture does not change the stored knob value,
and toggles once per Shift hold. Smooth moves the read window gradually.
The vocoder does not produce tape-style pitch movement while Start moves.
Jump moves the window without deliberately muting or resetting playback;
overlap-add smooths the change, but discontinuous material may still produce
artifacts.
Hold Shift and turn Blur to toggle between Continuous and Quantized speed modes.
The mode stays selected after Shift is released, and the Blur knob continues to
control speed normally. Continuous mode ranges from `-2×` at minimum through
`0×` at noon to `+2×` at maximum; `-1×` and `+1×` are approximately at 10 and
3 o'clock Quantized mode steps through `-2, -1.5, -1.25, -1, -0.5, -0.25,
0.01, 0.25, 0.5, 1, 1.25, 1.5, 2×` across the knob travel.
Continuous mode has an exact +1× detent across
80.5–85.5% of the mapped Blur value (about 3 o'clock), with smooth transitions on either side.
Physical knob positions remain approximate: CV and LR-mode offsets affect the
mapped value.
Run `make test-speed-controls` to check the detent and quantized-mode gesture.
Hold Shift and move Reflect (Pitch) to toggle
between continuous pitch and semitone steps. The setting remains selected
until toggled again or reset; it starts in continuous mode. Quantized pitch
provides 25 steps from −12 to +12 semitones, with unison at the center.
Smooth Start/Length changes smaller than 0.05% of the
region (at least 2 samples) are ignored so knob and CV noise does not move the
window under the vocoder; larger changes are followed as before.
Playback at exactly 1× speed and unison pitch reads
the loop directly instead of through the vocoder, with the same loop period.
Leaving unity re-arms the vocoder from the current position with a short
fade-in. Define `KARMA_NATIVE_NO_UNITY_BYPASS` to disable this.
Continuous pitch has a ±2% dead zone at noon that holds exactly 1.0, because
the vocoder's fidelity degrades over repeated passes at ratios just off unison.
The gesture uses physical knob movement rather than CV; on release the
current knob/CV value resumes controlling pitch. LR-mode offsets still apply.

Hold Shift and move Mix to set the record input
level; unshifted Mix still sets live monitoring, except while Record is held,
when you hear the input at the record level being written. Hold Shift and move Atmosphere
(Loop) to set sound-on-sound retention; unshifted Atmosphere still sets loop
monitoring. These are continuous settings, not toggles. They start at 80%
record level and zero retention. A physical knob movement activates each
shifted adjustment; CV contributes to its value. L and R modes adjust only the
selected channel, while LR sets both channels to the same value.

Once an adjusted knob is released from Shift, its monitoring level stays put
until the knob/CV value returns to or crosses its position at Shift entry.
The knob then resumes normal monitoring control. The physical minimum still
mutes monitoring once normal control has resumed.

Ordinary overdub writes `(input × record level) + (existing sample ×
retention)` into the loop. Zero retention replaces the existing sample; full
retention adds the input to all of it. This sum is not clipped, so repeated
overdubs can exceed available headroom. The first recording into an empty
loop and a Shift-first replacement ignore old samples but still use the
record level. Press Shift after Reverse to adjust these levels during an
overdub without starting a replacement. Releasing Shift during a replacement
ends its length capture; pressing Shift again during the same Reverse hold
does not restart it.

LED 1 glows green in L mode, LED 4 glows blue in R mode, and both glow in LR
mode. LED 2 flashes green when the L loop restarts; LED 3 flashes blue when
the R loop restarts.

## USB persistence (parked)

USB loop persistence is disabled in the current firmware: it does not read a
file at startup, write audio to disk, or create a log file. Recorded loops
remain in RAM until power-off. The earlier WAV load/save and `KARMA.LOG`
implementation is retained in the source for later experimentation, but it
caused unwanted playback interruption and is not active.

The previous build did not guarantee `KARMA.LOG` would appear. Logging was
best-effort: it silently returned if opening the log failed and ignored write,
sync, and close failures. It only attempted a log write after a storage
operation had run, which depended on USB being reported ready. Thus an empty
drive or Freeze LED alone could not show whether logging was attempted or why
it failed. The current build avoids that USB activity entirely.

The earlier recording crackles were traced to write-position precision and are
confirmed fixed on hardware.

Press and release **Shift** to cycle modes, regardless of how long it is held.
If a Shift secondary control, Shift+Reverse recording, or Shift+Freeze full
erase is engaged during the hold, its function runs and the channel mode does
not change. The firmware starts in LR to retain Phase 1 stereo behavior; the
cycle is LR → L → R → LR. LED 1 green indicates L, LED 4 blue indicates R, and
both indicate LR. Shift+Reverse records at 1x from the start of the buffer and
sets the working-loop duration to the held duration (up to 40 seconds).
Shift+Freeze on the button starts a bounded, incremental full-buffer erase;
the loop component is cut immediately, while any dry mix remains audible. The
full erase clears both channels, stops playback, and removes pending loop-end
LED flashes; the gate alone does not trigger a full erase. Shift+Drop Out sets
the dropout duration ratio. The Reverse
LED is red only while recording; Freeze indicates erase activity only, blue
while progressively erasing and magenta during a full erase. Neither LED
indicates USB or persistence status. Input is monitored at unity while
recording, and the Aurora build does not build or flash the VST.

### Build and flash quick start

Build without flashing with `./scripts/build-aurora.sh`. To build and flash the
looper, run `./scripts/flash-aurora-dfu.sh`. The flash script builds first,
then waits for the module's Daisy bootloader.

LED 1 identifies the current startup step: blue is left voice initialization,
cyan is left ready, yellow is right voice initialization, magenta is both voices
ready, orange is buffer clearing, and white is buffers cleared. It turns
magenta again before audio startup and green once `StartAudio` returns; red
indicates a fatal startup error. USB status is not shown while USB host
logging and persistence are disabled.

Build flags (all optional; use a fresh `BUILD_DIR` whenever one changes):

| Flag | Default | Effect |
|------|---------|--------|
| `NATIVE_MAX_FFT` | 1024 | 1024 keeps the looper in DTCM; 2048 allows `fft-size` 2048 and places it in AXI SRAM |
| `NATIVE_TRANSIENT_RESET` | 0 | Compile in the spectral-onset phase reset (`transient-reset-percent` then controls it) |
| `NATIVE_TRANSIENT_ADAPTIVE` | 0 | Adaptive detection floor; requires `NATIVE_TRANSIENT_RESET=1` |
| `NATIVE_PIN_UNITY` | 0 | Pin speed and pitch to 1x for audio-quality isolation |
| `CPU_LOAD_DIAGNOSTIC` | 0 | LED 2 red for 1.5 s after any callback reaches its time budget; LED 3 amber while average load is at least 80% |
| `CALLBACK_DEADLINE_DIAGNOSTIC` | 0 | Bounded timing measurement; requires `CPU_LOAD_DIAGNOSTIC=1` |
| `AUDIO_BLOCK_SIZE` | 256 | 96 or 256 frames; 256 gives about 5.33 ms per callback at 48 kHz |

For example:
`NATIVE_TRANSIENT_RESET=1 NATIVE_TRANSIENT_ADAPTIVE=1 NATIVE_MAX_FFT=2048 CPU_LOAD_DIAGNOSTIC=1 BUILD_DIR=build-native ./scripts/flash-aurora-dfu.sh`.

### Native vocoder

Playback uses a 48 kHz native stereo voice with the looper's recording, replacement overdub, erase, levels, windows and
control mapping. It uses a 1024-point CMSIS real FFT, 256-sample hop,
per-channel peak-locked phase propagation and time-domain pitch resampling.
Native erase clears every sample traversed by its head, including at speeds
above 1x; holding erase for one full traversal clears the selected window.
`NATIVE_TRANSIENT_RESET=1` optionally enables an experimental spectral-onset
phase reset in the native voice. It is off by default. Each channel detects spectral increases independently;
this may sharpen attacks but can also introduce artifacts or stereo differences.
It adds CPU work, which must be evaluated on the device. It does not change
the current pitch resampler or add an anti-alias filter.
`NATIVE_TRANSIENT_ADAPTIVE=1` is a separate opt-in refinement requiring
`NATIVE_TRANSIENT_RESET=1`: it replaces the fixed detection floor with a
decaying per-channel reference, so quieter attacks can trigger phase resets.
Quiet noise can also trigger it; this and stereo consistency need listening
tests. Use a fresh build directory when changing these flags.

Firmware reads an optional `fft-config.json` from the USB drive at boot (waiting up
to 1.5 s for the drive; USB is shut off afterwards). See
`reference-docs/fft-config.json`, which lists every key at its default value. Missing
drive, file or key leaves the default; unknown keys and malformed values are
ignored; numbers outside a range are clamped. Keys may be integers or decimals,
inside `settings` or at the top level.

| Key | Default | Range | Effect |
|-----|---------|-------|--------|
| `fft-size` | 1024 | 512, 1024, 2048 | Native vocoder FFT length |
| `hop-size` | 256 | 128, 256, 512 | Native vocoder hop; `fft-size / hop-size` must be at least 4 |
| `peak-phase-locking` | 1 | 0–1 | 1 locks bins to spectral peaks; 0 propagates every bin independently |
| `window-shape` | 0 | 0–2 | Analysis/synthesis window: 0 Hann, 1 sqrt-Hann, 2 Hamming (gain is normalised for each) |
| `interpolation` | 1 | 0–1 | Loop resampling into each grain: 0 linear, 1 cubic (Catmull-Rom) |
| `quiet-bin-floor-db` | -120 | -120–0 | Bins this many dB below the loudest bin keep their analysis phase instead of being propagated; -120 is off |
| `transient-reset-percent` | 0 | 0–100 | 0 is off, 100 resets phases on every grain (needs `NATIVE_TRANSIENT_RESET=1`) |
| `transient-trigger-max-percent` | 30 | 0–100 | Trigger (spectral increase as % of grain energy) at 0% |
| `transient-trigger-curve` | 2 | 0.1–8 | Trigger = max × (1 − percent/100)^curve |
| `transient-floor-percent` | 0.01 | 0–100 | Adaptive floor as % of the decaying reference energy (needs `NATIVE_TRANSIENT_ADAPTIVE=1`) |
| `transient-floor-memory-ms` | 530 | 1–60000 | How long the reference remembers a loud grain |
| `window-hold-percent` | 0.05 | 0–5 | Smooth Start/Length changes smaller than this % of the region are ignored (min 2 samples) |
| `loop-fade-ms` | 25 | 0.1–500 | Fade-in at each loop restart |
| `start-length-smooth-ms` | 5 | 0.1–500 | Smooth-mode Start/Length slew time constant |
| `jump-fade-ms` | 5 | 0.1–200 | Fade length for Jump-mode Start/Length changes |

With the defaults, the transient trigger is 30% × (1 − percent/100)²: about 29%
at 1, 7.5% at 50, 1.2% at 80 and 0.03% at 99. 100 is an experimental extreme: it
keeps each grain's own analysis phases, so expect smearing or graininess. The
curve is an untuned guess. Unlocked phases (0) is the classic per-bin phase
vocoder and typically sounds phasier on tonal material.

`fft-size` and `hop-size` change latency, bass resolution and CPU load. A
larger FFT gives finer bass but smears attacks, and a smaller hop costs more
CPU per second. Plan on roughly twice the per-grain cost at 2048, so
2048/512 should cost about the same as 1024/256 per second. An invalid pair is
ignored and the defaults stay. 2048 needs a build with `NATIVE_MAX_FFT=2048`,
which moves the looper from DTCM to AXI SRAM (`native-axi-ram.lds`) and may cost
speed; the default `NATIVE_MAX_FFT=1024` keeps it in DTCM and rejects 2048.
Use a fresh build directory when changing it.

Cubic interpolation was measured on a host probe: with an 8 kHz tone at pitch 0.7
and 1.5 the signal-to-distortion ratio improved from about 28 to 36 and from 27
to 41 dB, and it made no difference at 2 kHz. It still has no anti-alias filter,
so large upward pitch shifts can alias. The quiet-bin gate is a gentler fix for
gurgle on noisy material, since phase-propagating bins that are mostly noise
adds little; it also skips the rotation for those bins, which saves a little
CPU. Both need listening tests.
The CMSIS FFT setup (`shared/src/CmsisFft.c`) and alignment-safe bit-reversal
helper allocate once at initialization, not during grain processing. See
[`reference-docs/bungee-experiment.md`](reference-docs/bungee-experiment.md)
for why the former Bungee engine was removed.

Run `make test-native-vocoder test-native-stereo` for host reconstruction,
tone pitch and speed, forward/reverse window wraps, stereo independence, and
basic recording/overdub/erase/level tests. These are not a complete audio
quality evaluation and do not measure Daisy performance. This is a prototype:
linear pitch resampling has no anti-alias filter, stereo phases are processed
independently, and changing controls, transient quality, CPU load and startup
cost need further measurement on hardware.
`make test-native-transients` checks the optional reset on synthetic impulses
and repeats the native tone and window tests with it enabled.
`make test-native-record-controls` checks shifted levels, record gestures and
overdub arithmetic. `make test-native-passes` separately checks a synthetic mono record/release
against three unity-speed, unity-pitch playback passes, including loop seams.

For a bounded audio-callback timing experiment, set
`CPU_LOAD_DIAGNOSTIC=1 CALLBACK_DEADLINE_DIAGNOSTIC=1`. After recording, raising Loop measures the next 375
playback callbacks for a 256-frame build (two seconds of audio), then mutes
the loop until reset so the foreground can display the latched results.
LED 1 green means the measurement completed; LED 2 red means at least one
user callback took at least its 5.33 ms nominal budget; LED 3 amber means
consecutive measured callback starts were at least 8 ms apart; and LED 4
amber means mean user-callback duration was at least 80% of the budget.
Callback timing excludes libDaisy's surrounding audio conversions and does
not directly measure DMA deadlines. A delayed or missing LED 1 is inconclusive,
and LED updates still depend on the foreground running. Reset to repeat; the
measurement itself adds overhead. Run `make test-deadline-probe` for the
timer threshold checks and `make test-native-stereo` for host comparisons
of the stereo looper with independent mono voices.

USB startup logging and its readiness wait are disabled while USB persistence
is unused; this avoids delaying audio startup for a drive that the prototype
does not write to.

The flash script uses the Daisy bootloader (`0483:df11`), not STM32 ROM DFU.
Keep the Daisy connected to the computer's USB device port, restart with RESET,
then press BOOT while the bootloader's pulsing grace-period LED pattern is
active. `dfu-util` is required; on macOS, install it with `brew install
dfu-util`. The firmware uses `APP_TYPE=BOOT_SRAM` and is written to QSPI at
`0x90040000`.

To build without flashing, run `./scripts/build-aurora.sh`. To stage the binary
on the Aurora USB update volume, first build and then run:

```sh
./scripts/stage-aurora-firmware.sh /Volumes/AURORA
```

The staged binary is `Karma.bin`; safely eject the drive, insert it into Aurora,
and power-cycle the module. Override the ARM toolchain path with
`GCC_PATH=/path/to/gcc-arm-none-eabi/bin`.

Run portable native looper/control tests with `make test`. For Phase 2 hardware
testing, flash with `./scripts/flash-aurora-dfu.sh`. For L mode, patch a source
to In L and monitor Out L; for R mode use In R and Out R. LR uses both direct
routes. Check recording with Mix fully wet for playback and test Freeze erase
at full wet to distinguish erased content from the dry input. Tap Shift
through LR, L, and R; record and erase in each mode. Test
Warp and Time changes, Blur forward/reverse/stop, Shift+Mix panning,
Shift+Reverse length capture, and Shift+Freeze full erase. The earlier Phase 1
hardware checks reported clear playback, working Mix, and working playback
Plus progressive erase. Initial Phase 2 hardware feedback: L/R-mode recording
was not apparent while LR recording worked; playback sounded rough, Freeze
crackled and seemed to reduce level, and the Time range felt inconsistent.
The current update scales Time within the working-loop duration, starts at a
four-second working loop, uses a peak-safe linear crossfade at loop seams and
for dry/wet mix, and fades the wet output during progressive erase.
The repeated playback crackles were traced to precision loss in the recording
write cursor; a sample-unit cursor fixed the issue, confirmed on hardware.
Reflect/Atmosphere operate only on loop playback. Full 40-second capacity and
seam behavior remain unverified.

## Current Best build command

NATIVE_TRANSIENT_RESET=1 NATIVE_TRANSIENT_ADAPTIVE=1 NATIVE_MAX_FFT=2048 CPU_LOAD_DIAGNOSTIC=1 BUILD_DIR=build-native-v8-fft2048 ./scripts/flash-aurora-dfu.sh | build-aurora.sh

## VST test build

The JUCE VST3 currently provides stereo pass-through and an Aurora-style
layout as a desktop test harness. It does not yet contain the Karma looper.
Build/install it separately with:

```sh
./scripts/build-vst.sh
```

Requirements: CMake 3.22+, a C++17 compiler, and JUCE 9 (or compatible). Set
`JUCE_SOURCE_DIR` if JUCE is not at the default local path. JUCE licensing
terms apply; review the [JUCE license](https://github.com/juce-framework/JUCE/blob/master/LICENSE.md)
before distributing the plugin.

In VS Code, `Cmd+Shift+B` runs **Build & Flash Aurora Firmware**. Choose
**Build & Stage Aurora Firmware** from `Terminal > Run Task...` for the USB-drive
update path, or **Build and Install VST3** for the desktop harness.

## Resources

The [`reference-docs/`](./reference-docs/) directory indexes project
documentation and external references for Aurora, alternate firmware, JUCE,
and Daisy/libDaisy.

## Status

Phase 0 hardware checks and Phase 1 stereo looper were hardware-tested. Phase 2
mode selection, per-channel controls, loop-window/speed controls, and Shift
transport gestures are implemented and covered by portable tests; Phase 3
effects are implemented, with Atmosphere heard on hardware and Reflect still
awaiting a clearer check. USB WAV persistence is implemented but parked and
disabled because file I/O interrupted playback; the active firmware performs
no USB reads or writes. The Karma looper in the JUCE harness remains
unimplemented.
