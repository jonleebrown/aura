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

To build a baseline image that bypasses Bungee but uses the native loop
reader, interpolation, transport, and normal input/loop mixing, run:

```sh
./scripts/build-aurora-buffer-baseline.sh
```

The image is `firmware/build-buffer-baseline/Karma.bin`, separate from the
normal build output. Blur controls native playback speed; Reflect's Bungee
pitch processing is bypassed. It is build-only and does not flash the module.

The default firmware initializes SDRAM and clears two 40-second buffers. It
starts in **LR** mode with no loop region. Playback is silent until a loop is
explicitly recorded. The first **Reverse** recording (button or gate) on an
empty buffer records from index zero and sets the loop length to the hold
duration. Releasing Reverse starts playback of that loop. Once a loop exists,
Reverse overdubs from the playhead, writing one input sample per frame in
forward buffer order, regardless of Blur. Playback speed and pitch affect only
the loop read path, which always goes through Bungee in normal firmware; they never alter
the live-input route or recording write rate. The write cursor wraps within
the active playback window. Hold **Shift+Reverse** to replace an existing loop
with a new recording from index zero; its duration is the hold time. You can
press Shift before or after Reverse. Hold **Freeze**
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
controls Bungee playback speed/direction, and Reflect controls Bungee pitch
independently. Blur maps linearly from -2x at minimum through 0x at noon to
+2x at maximum; approximately 9 and 3 o'clock are -1x and +1x. Reflect maps
from 0.5x at minimum through 1x at noon to 2x at maximum. Mix
controls input level and Atmosphere controls loop-return level. For the current
audio-quality isolation build, Bungee speed and pitch are pinned to 1x;
the Blur/Reflect mappings remain in firmware behind
`bungeeKnobMappingEnabled` for later re-enabling. The Bungee adapter currently
uses a -1 synthesis-hop adjustment. Recording captures the input after the Mix
level is applied; loop playback is a separate return and is never written back
into the recording.
The output sums the independently controlled live-input and loop-return paths,
then applies a fixed 0.5 output gain (6 dB headroom). Time uses a squared curve
over the current working-loop duration.
At zero loop level, loop rendering is skipped entirely, leaving the live input
path independent of Bungee processing.

### Clean default setup

For a clean, full-loop reference, leave CV inputs unpatched and set Start fully
counter-clockwise, Length fully clockwise, Mix fully clockwise, and Atmosphere
fully counter-clockwise. Speed and pitch are pinned to `1x` regardless of Blur
and Reflect positions. This bypasses time/pitch changes and Drop Out. This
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
and toggles once per Shift hold. Smooth moves the read window gradually,
producing tape-style pitch movement. Jump fades the wet signal out over 5 ms,
moves directly to the new window, then fades back in over 5 ms to avoid clicks.
Hold Shift and turn Blur to toggle between Continuous and Quantized speed modes.
The mode stays selected after Shift is released, and the Blur knob continues to
control speed normally. Continuous mode ranges from `-2×` at minimum through
`0×` at noon to `+2×` at maximum; `-1×` and `+1×` are approximately at 9 and
3 o'clock. Quantized mode steps through `-2, -1.5, -1.25, -1, -0.5, -0.25,
0.01, 0.25, 0.5, 1, 1.25, 1.5, 2×` across the knob travel.

Drop Out (the Atmosphere
control) schedules volume cuts, sample-rate reduction, white or pink noise,
and short repeat/stutter events. Four slow
LFOs modulate the event probabilities from the shared Drop Out baseline; set
Drop Out fully counter-clockwise for bypass. Hold Shift and move Drop Out to
adjust event duration as a proportion of the active loop window. At minimum
Shift+Drop Out, Noise, Level Drop, and Sample Reduction target 10 ms regardless
of loop-window length. Turning it up grows the target smoothly toward the
active loop-window length, with randomized variation increasing along the
range. Stutter uses the same loop-relative scale, split into four repeats;
each slice has a 10 ms minimum and 2-second cap. Playback speed does not change
event duration. The playhead pauses for the repeats, then playback resumes.
Drop Out events are cancelled during
record and erase. Effects are not applied to input monitoring or written into
the loop buffer.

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

All loop playback uses Bungee's granular stretcher, including unity speed and
pitch. For current audio-quality isolation, speed and pitch are pinned to 1x
and the synthesis-hop adjustment is -1. The host fidelity test compares the
adapter output with the requested source samples at unity; it requires
normalized RMS error no greater than 0.01. The earlier recording crackles were
traced to write-position precision and are confirmed fixed on hardware.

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

For startup diagnosis, run
`BUILD_DIR=build-bungee-hopminus1-diagnostic ./scripts/flash-aurora-dfu.sh`.
This diagnostic restores Bungee's `-1` synthesis-hop adjustment from the
earlier `somewhat working bungee` revision while keeping the current allocator,
scratch buffers, and loop integration.
LED 1 identifies the current step: blue is left Bungee initialization, cyan
is left ready, yellow is right Bungee initialization, magenta is both voices
ready, orange is buffer clearing, and white is buffers cleared. It turns
magenta again before audio startup and green once `StartAudio` returns; red
indicates a fatal startup error. USB status is not shown while USB host
logging and persistence are disabled.

For the unity Bungee CPU-load diagnostic, run
`CPU_LOAD_DIAGNOSTIC=1 BUILD_DIR=build-unity-bungee-cpu ./scripts/flash-aurora-dfu.sh`.
Speed and pitch remain pinned to 1x. LED 2 turns red if any measured audio
callback reaches or exceeds its processing-time budget; LED 3 turns amber
when average callback load reaches 80%. These two LEDs are repurposed while
this diagnostic is enabled. The default audio block size is 96 frames. To
compare with a larger 256-frame callback and its approximately 5.33 ms
processing budget at 48 kHz, set `AUDIO_BLOCK_SIZE=256`. The CPU meter uses
the configured block size when calculating its load.

For a true left-voice-only comparison, run
`CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUILD_DIR=build-bungee-left-only ./scripts/flash-aurora-dfu.sh`.
The right output and right-channel looper processing are disabled, unlike L
mode in the normal firmware, which only selects the channel for record/erase.

For diagnosing loop-buffer memory independently of Bungee, the bypass can use
a half-second maximum loop (`SHORT_LOOP_DIAGNOSTIC=1`). Compare it first in
SDRAM, then in RAM_D2 with `INTERNAL_LOOP_DIAGNOSTIC=1`:

```sh
CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_BYPASS=1 \
  SHORT_LOOP_DIAGNOSTIC=1 AUDIO_BLOCK_SIZE=256 BUILD_DIR=build-loop-short-sdram \
  ./scripts/flash-aurora-dfu.sh
CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_BYPASS=1 \
  SHORT_LOOP_DIAGNOSTIC=1 INTERNAL_LOOP_DIAGNOSTIC=1 AUDIO_BLOCK_SIZE=256 \
  BUILD_DIR=build-loop-short-internal ./scripts/flash-aurora-dfu.sh
```

Clear and record the same short sound after each flash. This is a diagnostic,
not the normal firmware: clips are limited to half a second, loop contents do
not persist across flashes, and the internal build uses about 192 KB of RAM_D2.
The internal-memory linker fragment emits region declaration warnings.
For an address-sensitive SDRAM comparison, add
`HIGH_SDRAM_LOOP_DIAGNOSTIC=1` to the short SDRAM build; this reserves unused
space before the short buffers so the left buffer starts at the same address
as in the 40-second bypass build. This diagnostic requires Bungee bypass.

The Bungee submodule has opt-in scalar math experiments. To build all three
with a fresh build directory:

```sh
BUNGEE_UNIT_PHASE=1 BUNGEE_FAST_ATAN2=1 BUNGEE_COMPACT_PARTIALS=1 \
  BUILD_DIR=build-bungee-phase-experiment ./scripts/build-aurora.sh
```

Each flag defaults to `0` and may be enabled independently. The following
additional diagnostic flags are also available:

* `BUNGEE_CMSIS_FFT=1` selects CMSIS real FFTs for supported lengths.
  The synthetic impulse-train host comparison exceeds the fidelity threshold,
  so this is not yet a validated replacement.
* `BUNGEE_CMSIS_VECTORS=1` uses CMSIS for analysis window multiplication and
  synthesis overlap-add.
* `BUNGEE_INTERNAL_SCRATCH=1` puts the two adapter input buffers in internal
  RAM_D2 instead of SDRAM, using about 128 KiB there. It does not move Bungee's
  heap, FFT scratch or hot code into DTCM/ITCM.

Use a distinct
`BUILD_DIR` whenever changing flags, since the Makefile does not track flag
changes in existing object files. `BUNGEE_FAST_ATAN2` is an approximation;
it passed the current synthetic comparison but needs listening tests.
None of these options has been timed or listening-tested on hardware. The
RAM_D2 linker fragment currently produces region declaration/redeclaration
warnings, even though the experimental build links. See
`lib/bungee/README.md` for the host comparison and optional WAV exports.

To compare Bungee's forward-only streaming API at unity speed and pitch, run
`CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_STREAMING_DIAGNOSTIC=1 BUILD_DIR=build-bungee-streaming-cpu ./scripts/flash-aurora-dfu.sh`.
The diagnostic feeds Bungee in 48-frame blocks and pauses stream processing
while recording, so playback starts from the completed loop. The host adapter
check is `make test-streaming`. Bungee documents similar CPU performance for
its granular and streaming APIs; this test determines whether this integration
behaves differently on the Aurora.

For a granular 24 kHz Bungee test while Aurora audio remains at 48 kHz, run
`CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_LOW_RATE_DIAGNOSTIC=1 BUILD_DIR=build-bungee-24k-cpu ./scripts/flash-aurora-dfu.sh`.
The diagnostic applies a low-pass filter before decimating loop input and
linearly interpolates Bungee output back to 48 kHz. This reduces loop
bandwidth above approximately 10.8 kHz and is not the normal firmware mode.
Run `make test-low-rate` to check the host adapter.
For a record/release regression using a three-second synthetic melody, run
`make test-record-playback`. It compares the low-rate loop with the captured
source after the initial fade and after wrapping, repeats after clearing, and
also reports the direct bypass's error. It uses scalar PFFFT and scalar Eigen;
it cannot reproduce device timing or establish the quality of real recordings.
As currently written, the second take fails the fixed-alignment check: on the
Mac its best wider alignment is approximately 771 samples later. The bypass
also exhibits substantial drift against the capture, so it is reported but
not treated as the timing reference. The test deliberately returns nonzero.

To try the 24 kHz path with Blur and Reflect controlling Bungee speed and
pitch, add `BUNGEE_KNOB_MAPPING=1` to the build. Blur maps continuously from
-2x to +2x, with its midpoint at 0x; about three-quarters rotation is 1x.
Reflect maps from one octave down to one octave up, with its midpoint at 1x.
For example:
`CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_LOW_RATE_DIAGNOSTIC=1 BUNGEE_KNOB_MAPPING=1 BUILD_DIR=build-bungee-24k-knobs ./scripts/flash-aurora-dfu.sh`.

The same opt-in mapping works at 48 kHz when the low-rate diagnostic is off.
For a mono, 256-frame, direct-record-monitor listening experiment:
`CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_LOW_RATE_DIAGNOSTIC=0 BUNGEE_KNOB_MAPPING=1 BUNGEE_DIRECT_MONITOR_DURING_RECORDING=1 AUDIO_BLOCK_SIZE=256 BUILD_DIR=build-bungee-48k-controls ./scripts/flash-aurora-dfu.sh`.
Speed and pitch change playback, not the recording rate. Blur's physical
position for 1x is approximate, so this is not an exact comparison with the
unity-pinned build; CV offsets and the LR channel-control latch also affect
the mapping.

`make test-48k-passes` records a synthetic three-second melody and checks
three full-rate, unity-speed/pitch passes against the captured audio, including
the first 40 ms after each wrap, with scalar PFFFT and Eigen. It does not model
Daisy callback deadlines or prove that real recordings sound clean.

`BUNGEE_ALIGNED_GRAIN_COPY=1` enables an experimental 48 kHz grain input
copy that uses integer wrapping when the selected window start and length
are exactly sample-aligned. Fractional windows retain interpolation, while
skipping division for positions already inside the relevant bounds.
Run `make test-aligned-grain` for index/wrap comparisons.
`make test-stereo-grain-compare` compares baseline and optimized full-rate
stereo renders, including pitch changes, reverse and fractional windows.
`BUNGEE_INTERNAL_SCRATCH=1` independently places the input scratch arrays
in internal RAM_D2; it does not move the loop buffers, FFT workspace or Bungee
heap there. Neither option guarantees a CPU improvement on hardware.

To diagnose distortion that begins during recording, add
`BUNGEE_DIRECT_MONITOR_DURING_RECORDING=1`. This uses the direct loop reader
for monitoring while recording and resumes Bungee playback when recording
ends; it does not change the recorded input path. For example:
`CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_LOW_RATE_DIAGNOSTIC=1 BUNGEE_KNOB_MAPPING=1 BUNGEE_DIRECT_MONITOR_DURING_RECORDING=1 BUILD_DIR=build-bungee-24k-record-monitor ./scripts/flash-aurora-dfu.sh`.
The direct monitoring and async recording read-head regression is
`make test-direct-monitor`.

To distinguish Bungee reset/preroll cost from grain-generation cost, add
`BUNGEE_STAGE_TIMING_DIAGNOSTIC=1`. LED 2 turns red if the maximum measured
reset/preroll takes at least 80% of one callback budget; LED 3 turns amber if
grain generation reaches the same threshold. This diagnostic requires
`CPU_LOAD_DIAGNOSTIC=1`.

For the callback/foreground stall investigation, additionally set
`BUNGEE_STALL_DIAGNOSTIC=1` along with both timing and CPU diagnostics. The
four numbered LEDs are repurposed and their indications latch until restart:

- LED 1 red: the foreground observed no completed callback for 100 ms after
  at least one callback had completed.
- LED 2 red: a completed callback reached its full time budget.
- LED 3 red/green/blue: respectively, input-grain preparation,
  analysis+synthesis, or Bungee `preroll` took at least 25% of a callback
  budget in one call. Colors combine when more than one threshold is hit.
- LED 4 red: a callback observed no foreground progress for 100 ms after
  the foreground had started.

The 256-frame, 48 kHz budget is about 5.33 ms, so the per-stage threshold is
about 1.33 ms. The stage maxima are individual calls, not totals across a
callback. LED updates require the foreground to run; a complete lockup may
prevent a warning from being displayed. The measurements can themselves add
overhead, and the 100 ms watchdog observations cannot determine the cause of
a stall. Exercise and read the indicators after turning the loop level down.
The portable progress watchdog checks run with `make test-progress-watchdog`.

For a bounded audio-callback timing experiment, set
`CPU_LOAD_DIAGNOSTIC=1 CALLBACK_DEADLINE_DIAGNOSTIC=1` without stall or
async diagnostics. Without stage timing enabled, it uses the indicators
described below. After recording, raising Loop measures the next 375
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
timer threshold checks and `make test-stereo-isolation` for host comparisons
of the stereo looper with independent mono voices.

For a rough breakdown over the same measurement window, add
`BUNGEE_STAGE_TIMING_DIAGNOSTIC=1`. LED 1 is green on completion. LEDs 2,
3 and 4 show total stereo Bungee analysis, Bungee synthesis, and the
remaining user-callback work (including grain-input preparation) respectively. Each indicates
its share of the total callback budget: off below 25%, green 25–49%, yellow
50–74%, red 75–99%, or magenta at least 100%. These are aggregate durations
including interrupt preemption and measurement overhead; a single bin can
exceed 100%, and the bins do not individually show maximum callback latency.
DMA and libDaisy conversions are outside the measured user callback.

For an experimental scheduled background-worker test, add
`BUNGEE_ASYNC_DIAGNOSTIC=1`. Bungee generation runs in a low-priority PendSV
handler, which is preemptible by the higher-priority audio DMA interrupt. It
fills bounded single-producer/single-consumer queues to 512 prepared samples;
the audio callback only consumes them. PendSV processes one bounded batch per
audio-callback request and does not self-reschedule, allowing the foreground
loop to run even when Bungee cannot produce output. While recording,
monitoring uses the direct reader and Bungee is paused, then reset and resumed
after record release. This is a diagnostic architecture, not a default mode:
queue underruns produce gaps in the loop return. LED 2 latches red if the
audio callback requests a sample after the worker has started but the output
queue is empty; LED 3 turns amber at 80% average audio-callback load. For
example, to test the left-only 24 kHz path with 256-frame audio blocks:
`CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_LOW_RATE_DIAGNOSTIC=1 BUNGEE_LOW_RATE_HZ=24000 BUNGEE_ASYNC_DIAGNOSTIC=1 AUDIO_BLOCK_SIZE=256 BUILD_DIR=build-bungee-24k-pendsv ./scripts/flash-aurora-dfu.sh`.

For a higher-bandwidth comparison, set `BUNGEE_LOW_RATE_HZ=32000` and use a
distinct build directory, for example
`CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_LOW_RATE_DIAGNOSTIC=1 BUNGEE_LOW_RATE_HZ=32000 BUILD_DIR=build-bungee-32k-cpu ./scripts/flash-aurora-dfu.sh`.
This preserves frequencies below approximately 14.4 kHz before conversion
back to the 48 kHz hardware rate. Verify the adapter with
`make test-low-rate BUNGEE_LOW_RATE_HZ=32000`.

To test the same 32 kHz left-only path with a 256-frame audio block, use
`CPU_LOAD_DIAGNOSTIC=1 BUNGEE_LEFT_ONLY_DIAGNOSTIC=1 BUNGEE_LOW_RATE_DIAGNOSTIC=1 BUNGEE_LOW_RATE_HZ=32000 AUDIO_BLOCK_SIZE=256 BUILD_DIR=build-bungee-32k-block256 ./scripts/flash-aurora-dfu.sh`.

Hop-adjustment comparisons are currently unsafe on the Aurora: both `0` and
`+1` builds stopped during left Bungee initialization (LED 1 stayed blue), so
they did not reach audio startup. The `-1` Bungee build starts but overloads
the audio callback; the Bungee-bypass build starts with clean audio and no
callback overrun.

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

Run portable looper/control tests with `make test`. For Phase 2 hardware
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
