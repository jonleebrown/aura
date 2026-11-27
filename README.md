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
Reverse overdubs at the playhead and stays within the active playback window;
each wrap overwrites that same window again. Hold **Shift+Reverse** to replace an
existing loop with a new recording from index zero; its duration is the hold
time. You can press Shift before or after Reverse. Hold **Freeze**
(or its gate) to erase progressively under the playback head. Overdub and
Freeze latch each channel's current playback window and speed when the control
is pressed, then follow that setting for the duration of the hold. Later
changes to Start, Length, or Speed affect playback of the resulting loop
segment. In LR mode both channels begin and end together, with each channel
using its own latched settings. Input routing is direct: L records to the L
buffer and R to the R buffer. No audio-level or jack-presence heuristic is
used.
The selected mode gates recording and erasing: **L** records/erases only
`In L`/the L buffer, **R** only `In R`/the R buffer, and **LR** records or
erases both corresponding channels. The unselected buffer is left unchanged;
stereo playback and output remain available in every mode.

The six knob/CV pairs are combined in software as `clamp(knob + CV, 0, 1)`;
Aurora's knob and CV accessors are independent. Warp controls loop start, Time
controls loop length from 0 to 100% of the current working-loop duration, Blur
controls playback speed/direction (including a zero-speed deadband), and Mix
controls a linear dry/wet blend that cannot boost correlated dry and loop
signals. Mix's first and last 1% of travel snap to exact dry and wet endpoints.
Time uses a squared curve over the current working-loop duration.

### Granular playback experiment

The optional custom granular build uses the captured loop as its source and
keeps direct playback as the default recovery path. Its six controls are:
Warp = Start, Time = Length, Blur = scan Speed, Reflect = grain Pitch, Mix =
live Input Monitor Level, and Atmosphere = Loop Level. Pitch spans -36 to +36
semitones. Blur scans from -4x through stopped at noon to +4x. Mix, Shift+Mix
recording level, and Atmosphere loop level each span 0 to 2x gain. The
Shift+Mix control-state default remains at 0.75 (about 3 o'clock), mapping to
1.5x record gain. These boosted levels can overload the output when combined,
so reduce them if you hear clipping.
Shift+Atmosphere resampling is not implemented in this first pass.

The current smoothing experiment uses 60 ms Hann-windowed grains and about
33 grain launches/sec at 1x. Grain launch rate increases with scan speed to
preserve overlap, up to about 133 grains/sec at 4x, using a fixed pool of 16
voices per channel. Output level is compensated as scan speed rises. Spray and
random panning are deliberately not exposed yet. Start and Length reuse the
existing captured-loop window.
The experimental build is separate from the known direct-playback build:

```sh
GRANULAR_EXPERIMENT=1 ./scripts/build-aurora.sh
GRANULAR_EXPERIMENT=1 ./scripts/flash-aurora-dfu.sh
```

It builds to `firmware/build-granular/Karma.bin`. Host tests check unity-pitch
continuity, level control, and independent pitch/scan-speed behavior. The
initial granular build was confirmed to boot and pass basic audio on Aurora;
this shorter-grain tuning still needs hardware listening and callback-load
testing.

### Clean default setup

For a clean, full-loop reference, leave CV inputs unpatched and set Start fully
counter-clockwise, Length fully clockwise, Blur/Speed near `+1×` (about 3
o'clock in Continuous mode), and Mix fully clockwise. Set Degrade (Reflect) and
Drop Out (Atmosphere) fully counter-clockwise. At zero, their Shift-controlled
wet mix and event duration do not enable either effect. Shift alone should not
change this sound. This setup should record and play back a loop close to the
input; the normal control values are smoothed over about 20 ms to prevent ADC
steps from modulating the read window or speed.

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

Degrade (the Reflect control) combines smooth read-head slip, controlled
random read-head jitter, soft overdrive, and 16-to-2-bit quantization on loop
playback. Both the jitter amount and bit-depth reduction increase continuously
with the Degrade knob. Its bottom 2% is a hard bypass to absorb small ADC
offsets at the knob stop. Hold Shift and use the same control to set its wet/dry
blend, which defaults to 100% wet. Shift+Degrade changes the blend only after
you move the knob; pressing Shift alone leaves it unchanged.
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

With Reflect bypassed, the clean DSP path contains no intentional saturation
or bit crushing. The previous equal-power dry/wet and seam blends could add up
to 3 dB when their signals
were correlated, so the clean default now uses linear blends. This addresses a
specific possible source of overdrive, but the hardware crackle is not yet
confirmed fixed. The latest hardware report says pass-through remains fine,
but loop playback is still louder and "squelchy." The latest report adds that
full-wet Mix sounds too loud, while a Mix position around 2 o'clock seems less
squelchy; the cause remains unknown. No output attenuation has been added
pending more level-matched hardware testing, since the user also likes the
possibility of intentionally overdriving the sound. This character is not
enabled intentionally; keep Reflect's blend at zero and Atmosphere fully
counter-clockwise to hear the clean path. Root-cause diagnosis is deferred
until after playback behavior is stable. A more recent observation isolates
the crackles to loop playback: the analog oscillator passes cleanly, and the
crackles recur at the same recorded positions across takes. The recording-head
write position was corrected to advance in sample units using double
precision, and a regression test checks every sample in a four-second capture.
The corrected firmware was reported clean on hardware.

Press and release **Shift** to cycle modes, regardless of how long it is held.
If a Shift secondary control, Shift+Reverse recording, or Shift+Freeze full
erase is engaged during the hold, its function runs and the channel mode does
not change. The firmware starts in LR to retain Phase 1 stereo behavior; the
cycle is LR → L → R → LR. LED 1 green indicates L, LED 4 blue indicates R, and
both indicate LR. Hold Shift with Mix to pan; Shift+Reverse records at 1x from
the start of the buffer and sets the working-loop duration to the held duration
(up to 40 seconds).
Shift+Freeze on the button starts a bounded, incremental full-buffer erase;
the loop component is cut immediately, while any dry mix remains audible. The
full erase clears both channels, stops playback, and removes pending loop-end
LED flashes; the gate alone does not trigger a full erase. Shift+Degrade sets
the degradation wet/dry blend, and Shift+Drop Out sets the dropout duration ratio. The Reverse
LED is red only while recording; Freeze indicates erase activity only, blue
while progressively erasing and magenta during a full erase. Neither LED
indicates USB or persistence status. Input is monitored at unity while
recording, and the Aurora build does not build or flash the VST.

### Build and flash quick start

Build without flashing with `./scripts/build-aurora.sh`. To build and flash the
looper, run `./scripts/flash-aurora-dfu.sh`. The flash script builds first,
then waits for the module's Daisy bootloader.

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
The custom granular engine is implemented behind the opt-in firmware build and
passes focused host tests. Its initial build passed basic audio checks on
Aurora; the current shorter-grain tuning awaits hardware testing.
