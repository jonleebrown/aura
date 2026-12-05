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
Time uses a squared curve over the current working-loop duration. In the
granular build it ranges from 5 ms (or the whole recording if shorter) to the
full captured length; the direct build ranges from zero to the full length.

### Granular playback experiment

The optional custom granular build uses the captured loop as its source and
keeps direct playback as the default recovery path. Its six controls are:
Warp = Start, Time = Length, Blur = scan Speed, Reflect = grain Pitch, Mix =
live Input Monitor Level, and Atmosphere = Loop Level. Pitch spans -36 to +36
semitones, with an exact unison detent at noon. In continuous mode, Blur scans
from -4x through stopped at noon to +4x, with an exact +1x detent around 3
o'clock (80.5–85.5% of control travel). Shift+Blur toggles quantized speed,
whose range is -2x to +2x. Mix and Atmosphere each span 0 to 2x monitor and
loop gain; these boosted levels can overload the output when combined.

Shift+Mix sets record level from 0 to 100%, with an initial level of 80%.
While holding Shift, move Mix to change the record level; it jumps to the
current knob/CV value. Pressing Shift alone leaves it unchanged. During
recording, live input is heard at record level instead of monitor level.
After releasing Shift, monitor level stays unchanged until Mix moves again.
Full clear stops
playback and cancels any in-progress capture; a new recording starts from
index zero after clearing finishes.
Shift+Atmosphere resampling is not implemented in this first pass.

Tap Shift to cycle **LR → L → R → LR-opts → L-opts → R-opts → LR**.
On LR-opts, LED 1 is yellow and LED 4 is red; on L-opts, LED 1 is yellow;
on R-opts, LED 4 is red. See
[Granular options controls](#granular-options-controls) for the controls on
these pages. Playback continues while editing. Reverse and Freeze,
including their gates and shifted gestures, do nothing on any options
screen; if held while leaving, they must be released before operating again.
Entering L, R, or LR retains each channel's previous playback settings. All
six controls wait for movement on page entry: moving a knob or changing its
CV by more than 2% of the normalized control range activates it and jumps the
setting to the current combined position. Smaller movement is ignored until
the threshold is crossed, to avoid accidental changes from control noise.
In LR, movement sets both channels together; LR has no separate Start or
Length offset. Patched CV is included in the combined position and may limit
the reachable range. +1x speed and unison pitch remain at their normal detents.
After Shift is released, each main control waits for movement again. Pitch spread
remains active at the unison detent, so set Time on LR-opts to zero
if every grain should play at unison.

Hold **Shift for three seconds** without moving a knob/CV or pressing Reverse
or Freeze to reset settings on both channels. LEDs 2 and 3 flash after one and
two seconds, then light at three seconds to confirm. The current page and
recorded loops are preserved, as are input
monitor, record, and loop levels. Start becomes zero, Length becomes the full
recording, Speed becomes +1x, Pitch becomes unison, and playback returns to
continuous speed and smooth window updates. Granular options return to their
startup USB configuration, or built-in defaults if no config was loaded; a
configured pitch spread can still vary individual grains. Settings changes
apply during playback and can change the sound. After reset, controls use
movement activation again; their settings can jump once moved. Moving a control,
or using Reverse/Freeze or their gates during the hold, cancels the reset
until Shift is released.

The current smoothing experiment uses 60 ms Hann-windowed grains and about
33 grain launches/sec at 1x. Grain launch rate increases with scan speed to
preserve overlap, up to about 133 grains/sec at 4x, using a fixed pool of 16
voices per channel. Output level is compensated as scan speed rises.
Start and Length reuse the
existing captured-loop window.

#### Granular options controls

LR-opts edits both channels together; L-opts and R-opts edit them independently.
Entering LR-opts preserves any differences until the relevant control moves.
Each setting
starts from the USB config or built-in default; edits last until reboot and
are not written back to USB. Each knob/CV pair waits for movement, then jumps
to its current combined value. Shifted controls activate separately; pressing
or releasing Shift alone does not change a setting. Patched CV may limit the
range you can reach.

| Knob | Setting | Range and effect | Config setting |
|---|---|---|---|
| Warp | Base grain duration | 5–1,000 ms on a logarithmic curve; around 71 ms at noon. New grains use the selected base duration. | `grain-duration-ms` |
| Shift+Warp | Duration variation | Sets both chance and range from 0 to 100%. When selected, a new grain varies uniformly above or below the base, clamped to 2–2,000 ms. | `grain-duration-variation-percent`, `grain-duration-chance-percent` |
| Blur | Position scatter chance | 0–100% chance that a new grain starts at a random offset. Above 52%, alignment switches off; below 48%, it switches back on. | `position-spread-chance-percent` |
| Shift+Blur | Position scatter range | 0–100% of the full recorded loop before or after the playhead, with a cubic curve for fine adjustment at the low end (25% knob = 1.56% of the recording; noon = 12.5%). Scattered grains can read anywhere in the recording; the playhead remains inside Start/Length. Both this and Blur must be above zero for scatter. | `position-spread-ms` (startup only) |
| Mix | Overlap | 0.05 at minimum, 0.25 at noon, and 5 at maximum. Below 1 creates gaps; higher values layer grains and increase CPU work. | `overlap` |
| Shift+Mix | Overlap jitter | 0–100% random variation of the time between grain launches, subject to the launch-rate cap. | `overlap-jitter-percent` |
| Time | Pitch chance | 0–100% chance that a new grain receives a pitch offset. | `pitch-spread-chance-percent` |
| Shift+Time | Pitch range | 0–36 semitones above or below the main pitch, in semitone steps. | `pitch-spread-semitones` |
| Reflect | Volume spread | 0–100% chance and range of attenuation, plus a grain-drop chance that reaches 50% at maximum. Higher settings lower average level. | `grain-volume-spread-percent` |
| Shift+Reflect | Window shape | Eight stepped amplitude envelopes, in order: Hann, triangle, square-root Hann, ramp up, ramp down, stepped up, stepped down, and short-fade square. Ramps and steps can click. | `window-shape` |
| Atmosphere | Maximum frequency | Logarithmic 20 Hz–20 kHz low-pass cutoff; fully clockwise bypasses it. | `max-frequency-hz` |
| Shift+Atmosphere | Minimum frequency | Logarithmic 20 Hz–20 kHz high-pass cutoff; fully counter-clockwise bypasses it. | `min-frequency-hz` |

Window-shape choices use hysteresis at their boundaries. The frequency controls do not change
playback loop level. Alignment radius (`grain-alignment-ms`) and sample
interpolation (`interpolation`) are config-only. Setting the alignment radius to zero disables alignment even
below noon on Blur.
On LR-opts, window-shape and alignment hysteresis follow the left channel when
the channels previously differ. Frequency cutoffs are constrained separately by
each channel's other cutoff, so they can remain different after a combined edit.

#### Granular configuration

The granular build reads an optional `granular-config.json` from the root of
the USB drive before audio starts. It waits up to 500 ms for a drive to be
detected; if one is detected, it allows up to 2.5 seconds total for it to
become ready. Without a drive or file it uses defaults. A drive that takes
longer than the detection window to connect may be missed; reconnect it and
restart. The example
[`reference-docs/granular-config.json`](reference-docs/granular-config.json)
contains all settings, with example filter cutoffs of 40 and 15000 Hz. Restart
after editing. A malformed, oversized, unreadable
or out-of-range file is rejected in full; LED 1 turns red for two seconds and
the firmware uses defaults. The same warning is shown if a detected drive
fails to become ready in time. Unknown or duplicate keys are rejected; omitted
keys use defaults. USB loop persistence remains disabled.

At audio start, output is muted for 10 ms and then fades in over 50 ms to reduce
software-level startup pops. Codec or analog power-up transients can still
occur and require hardware verification.

The built-in defaults are:

```json
{
  "settings": {
    "grain-duration-ms": 60,
    "grain-duration-variation-percent": 0,
    "grain-duration-chance-percent": 0,
    "position-spread-ms": 0,
    "position-spread-chance-percent": 0,
    "grain-alignment-ms": 2,
    "pitch-spread-semitones": 12,
    "pitch-spread-chance-percent": 0,
    "pitch-root": 0,
    "pitch-scale": 0,
    "grain-volume-spread-percent": 0,
    "overlap": 2,
    "overlap-jitter-percent": 0,
    "interpolation": 0,
    "window-shape": 0,
    "min-frequency-hz": 0,
    "max-frequency-hz": 0
  }
}
```

| Setting | Default | Accepted values | Description |
|---|---:|---|---|
| `grain-duration-ms` | `60` | `2`–`1,000` ms | Initial base grain duration; Warp edits it from 5–1,000 ms. |
| `grain-duration-variation-percent` | `0` | `0`–`100`% | Uniform additive variation around the base, clamped to 2–2,000 ms; e.g. 1,000 ms at 100% can reach 2,000 ms. |
| `grain-duration-chance-percent` | `0` | `0`–`100`% | Probability that a new grain uses the varied duration rather than the base. |
| `position-spread-ms` | `0` | `0`–`250` ms | Maximum random start offset before or after the playhead for scattered grains. |
| `position-spread-chance-percent` | `0` | `0`–`100`% | Probability of scattering each new grain. |
| `grain-alignment-ms` | `2` | `0`–`10` ms | Config-only alignment search radius. Zero disables the search; Blur above noon also disables it. |
| `pitch-spread-semitones` | `12` | `0`–`36` semitones | Maximum symmetric pitch offset; fractional values are rounded down to whole semitones. |
| `pitch-spread-chance-percent` | `0` | `0`–`100`% | Chance that a grain gets a pitch offset. |
| `pitch-root` | `0` | Integer `0`–`11`: C, C♯, D, D♯, E, F, F♯, G, G♯, A, A♯, B | Root note for scale-constrained pitches. |
| `pitch-scale` | `0` | `0` chromatic, `1` major, `2` natural minor, `3` major pentatonic, `4` minor pentatonic | Scale used to select grain pitches; chromatic does not need pitch detection. |
| `grain-volume-spread-percent` | `0` | `0`–`100`% | Random attenuation plus drop probability, increasing to 50% dropped grains at maximum. |
| `overlap` | `2` | `0.05`–`5` | Grain duration divided by nominal launch interval at speeds up to 1x; values below 1 make gaps. |
| `overlap-jitter-percent` | `0` | `0`–`100`% | Uniform random launch-interval variation around the nominal interval, subject to the pool safety cap. |
| `interpolation` | `0` | `0` = linear; `1` = cubic; `2` = nearest | Config-only audio sample interpolation. Nearest is intentionally rougher at fractional positions. |
| `window-shape` | `0` | `0` Hann; `1` triangle; `2` square-root Hann; `3` ramp up; `4` ramp down; `5` stepped up; `6` stepped down; `7` short-fade square | Grain amplitude envelope. Ramps and steps can click; square has 1 ms edge fades, capped at half the grain duration. |
| `min-frequency-hz` | `0` | `0` = off; otherwise greater than `0` and less than `24000` Hz | Per-grain high-pass cutoff. Frequencies below it are progressively attenuated. |
| `max-frequency-hz` | `0` | `0` = off; otherwise greater than `0` and less than `24000` Hz | Per-grain low-pass cutoff. Frequencies above it are progressively attenuated. |

Grain launch density increases with scan speed above 1x. For example, with
60 ms grains and overlap `2`, the engine launches about 33 grains per second
at 1x and 133 at 4x. The overlap limit keeps the fixed 16-grain pool within
capacity by capping launch rate at extreme speed and variation; consequently
actual overlap and gaps can differ from the selected value. For a fixed grain
duration at speeds up to 1x, with no jitter, 0.25 overlap has three grain
durations of silence and 0.05 has nineteen. Duration variation, jitter and
dropped grains change the gaps. A jittered interval ranges from the nominal
interval times `(1 - jitter)` to `(1 + jitter)`, but the minimum interval is
limited by grain-pool capacity, so large jitter can increase the average
interval and can still cause skipped launches. Overlap 5 normally has about
67% more active-grain work than overlap 3 at the same speed and duration;
actual callback cost depends on settings and must be measured on hardware.
Sparse settings do not amplify grains to compensate for silence. Changing a
setting rescales the pending launch countdown. Window tables are precalculated
at initialization and linearly interpolated during playback; the short-fade
square is calculated per grain to maintain its time-based fade. The
`interpolation` setting affects audio sample reads, not window lookup.

Mix edits overlap and jitter together on LR-opts or independently on L-opts and R-opts. Both
start from the USB config values and revert to them on reboot; edits are not
written to USB. Interpolation is configured in JSON. Changes apply to newly
scheduled intervals and grains, while active grains retain their original
interpolation and gain. During a transition, overlap,
loudness, or grain launches may temporarily vary until the old grains finish.

The config provides the base duration and initial variation for both channels.
Edits on LR-opts affect both channels; L-opts and R-opts affect only their channel.
All edits last until reboot; they
do not write back to USB. Newly launched grains use the new values; existing
grains finish at their original duration. Variation is uniform around the base:
for example, 60 ms at 50% chooses 30–90 ms when the probability test succeeds;
other grains use 60 ms. Durations beyond 2–2,000 ms are
clamped. At extreme variation, overlap and speed the launch rate is capped
for the 16-grain pool, with gain compensation; transitions between settings
may temporarily exhaust the pool and skip launches. Variation may alter
loudness and stereo texture even with compensation.

Shift+Warp sets the chance and
range together. If the config specifies different initial chance and range
values, they stay unchanged until Shift+Warp is moved. Configured
base durations below 5 ms remain in effect until Warp moves. Turn Shift+Warp fully down for predictable base durations;
with variation enabled, actual grain durations can be shorter than 5 ms or
longer than 1,000 ms.

Position spread and alignment use the config as the initial setting for both
channels; options-screen edits can be combined or independent and last until reboot. Spread
is chosen per grain with independent left/right random sequences. Scattered
grains read the full recorded region, not just Start/Length; the launch
playhead still scans within Start/Length. Other grains stay within that selected
window. The USB `position-spread-ms` value remains a fixed millisecond range
until Shift+Blur moves; afterward the range follows the full recorded loop's
length, including if a new recording changes it. At maximum, the random offset
is uniformly distributed from minus to plus one recorded length and wraps inside
the recording. Reset restores the configured millisecond range. Alignment is
enabled below 48% Blur and disabled above 52%; between
those thresholds it retains its previous state. The configured radius can be
zero to disable it regardless of Blur. Alignment
examines 17 evenly spaced candidate positions, comparing eight samples against
the strongest active grain before choosing the closest match. It is a bounded,
coarse search, not guaranteed to improve every sound; it can soften the
randomness of scatter. It runs at grain launch,
can add callback CPU spikes, and needs hardware headroom testing. With no
active reference grain, alignment is skipped. Existing grains are unchanged.

Pitch chance and range start from the USB config for both channels; options
edits can be combined or per-channel and are temporary. Selected grains choose
uniformly among nonzero semitone offsets in the configured range that land in
the configured scale. If there are no eligible offsets, the grain is unshifted.
The offset stays fixed for the grain's lifetime, while the main pitch control
still affects active grains. Stereo spread has been removed.

For non-chromatic scales, an experimental monophonic detector makes a best
guess at each selected grain's sampling position, targeting about 40 Hz–2 kHz
at 48 kHz. It examines up to about 37 ms of recorded audio (wrapping in the
grain's source region), even for short grains. The detected note includes the
main pitch setting. Silence uses A4 as a fallback; chords, noise, transients,
harmonics, very short loops and detuned audio may produce inaccurate notes.
Main-pitch changes after launch can also take a grain out of key. Detection
runs at grain launch and may cause CPU spikes or overruns, especially with
short grains, high overlap, or high scan speed. Hardware headroom and sound
quality have not been verified. Chromatic mode avoids detection.

Volume spread and window shape start from USB config for both channels and
options-screen edits can be combined or per-channel until reboot. Each scheduled grain has
a drop probability of `spread / 2`; otherwise, with probability `spread`, it
chooses a gain uniformly between `(1 - spread)` and `1`, and the remaining
grains stay at full gain. Random sequences are independent per channel.
This attenuates rather than boosts grains, so increasing spread lowers their
average level. Each grain keeps its selected gain and window until it ends;
changes apply to new grains. Each shape uses its own overlap normalization.
Mixed old and new grains during a change may temporarily alter loudness.

Cubic interpolation does not prevent aliasing when pitching up; nearest
interpolation can introduce additional aliasing. The engine
compensates output gain for overlap and window shape, but settings can still
change perceived loudness and texture. Non-default configurations need
hardware listening and CPU-headroom testing.

Older JSON files that specify a nonzero duration variation or position spread
but omit its new chance setting use 100% chance for that effect. Explicit
chance values override this compatibility behavior. An older file that sets
`grain-alignment-ms` to zero continues to disable alignment.
An older `pitch-spread-semitones` without a chance sets the chance to its old
range divided by 12, capped at 100%; offsets are now stepped, not continuous.
An obsolete `stereo-spread-percent` key is accepted only when zero. A nonzero
value rejects the config with the usual LED warning; remove the key to use it.

The frequency settings use independent per-grain first-order filters (about
6 dB per octave, with a -3 dB cutoff), applied after pitch-shifting and before
the grain envelope. They shape the playback output, not the recorded buffer
or live monitor. They are gentle slopes, not a brick-wall frequency window,
and are not anti-alias filters. Both are off by default. When both are enabled,
the minimum must be lower than the maximum, or the whole file is rejected. For
example, `min-frequency-hz: 200` and `max-frequency-hz: 8000` create a soft
band-pass. Filtering each grain costs additional CPU; check on hardware.

The options-screen frequency controls start at the USB settings for both
channels and can be edited together or independently until reboot. The bottom 1% of Shift+Atmosphere
bypasses the high-pass; the top 1% of Atmosphere bypasses the low-pass. The
remaining range uses a logarithmic scale with 20 Hz at the low end and 20 kHz
at the high end. If both filters are enabled, the cutoff being adjusted stops
just short of the other cutoff rather than crossing it; bypass is always
available. USB values outside 20 Hz–20 kHz are supported, but moving the
control brings them into range. Changes apply to new grains; existing grains finish
with their original filter coefficients. Coefficients are calculated at grain
launch when needed, not per sample. This can add callback CPU spikes while
turning the control, and old and new grains can temporarily sound different.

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
playback snaps to the captured region. In the direct build, L and R controls
follow the knob directly, while LR movement applies a clamped offset to each
channel's stored setting. The granular build instead uses the movement
activation described above. Window changes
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
producing tape-style pitch movement. In the granular build, Smooth holds Start
against fluctuations of up to 0.05% of the recorded region (at least two
samples); larger accumulated changes move the window normally. Jump fades the wet signal out over 5 ms,
moves directly to the new window, then fades back in over 5 ms to avoid clicks.
Jump ignores small Start/Length changes to prevent control noise repeatedly
triggering fades: Start uses 0.125% of the recorded region (minimum one sample),
while Length uses the smaller of that threshold and 1% of the shorter window
(minimum one sample). The latest target is applied at the end of fade-out;
changes during fade-in start a new transition after that fade completes.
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
cycle is LR → L → R → LR in the direct build; the granular build adds the
three options screens described above. LED 1 green indicates L, LED 4 blue
indicates R, and both indicate LR. In the direct build, hold Shift with Mix to
pan; Shift+Reverse records at 1x from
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
