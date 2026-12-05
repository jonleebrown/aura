#include "aurora/dsp/BootUsbWait.h"
#include "aurora/dsp/GranularVoice.h"
#include "aurora/dsp/KarmaControlState.h"
#include "aurora/dsp/RecordingCapture.h"
#include "aurora/dsp/ScreenButtonGate.h"
#include "aurora/dsp/ShiftHoldReset.h"
#include "aurora/dsp/StartupAudioFade.h"
#include "aurora/dsp/StereoLooper.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace
{
void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

bool Near(float actual, float expected, float tolerance = 0.0001f)
{
    return std::fabs(actual - expected) < tolerance;
}

void TestSettingsReset()
{
    using Controls = aurora::dsp::KarmaControlState;
    aurora::dsp::ShiftHoldReset hold;
    Require(!hold.Update(true, false, 100)
                && !hold.Update(true, false, 1099) && !hold.TakePulse()
                && !hold.Update(true, false, 1100) && hold.TakePulse()
                && !hold.TakePulse()
                && !hold.Update(true, false, 2100) && hold.TakePulse()
                && !hold.Update(true, false, 3099) && !hold.TakePulse()
                && hold.Update(true, false, 3100)
                && !hold.Update(true, false, 6000),
            "Shift hold resets once after three seconds");
    hold.Update(false, false, 6001);
    Require(!hold.Update(true, false, 7000)
                && !hold.Update(true, true, 7100)
                && !hold.Update(true, false, 12000)
                && !hold.TakePulse(),
            "other Shift activity cancels the hold until release");
    hold.Update(false, false, 12001);
    Require(!hold.Update(true, false, 0xfffffff0u)
                && hold.Update(true, false, 0xfffffff0u + 3000u),
            "hold timer handles tick counter wrap");

    for (int page = 0; page < 6; ++page)
    {
        Controls controls;
        aurora::dsp::GranularConfig config;
        config.grainDurationMs = 321.0f;
        config.grainDurationVariationPercent = 40.0f;
        config.grainDurationChancePercent = 80.0f;
        config.positionSpreadMs = 123.0f;
        config.positionSpreadChancePercent = 70.0f;
        config.overlap = 0.25f;
        config.overlapJitterPercent = 50.0f;
        config.pitchSpreadSemitones = 4.0f;
        config.pitchSpreadChancePercent = 30.0f;
        config.grainVolumeSpreadPercent = 25.0f;
        config.interpolation = 2;
        config.windowShape = 6;
        config.minFrequencyHz = 40.0f;
        config.maxFrequencyHz = 15000.0f;
        controls.SetGranularDefaults(config);
        controls.SetGranularControlsEnabled(true);
        float inputs[Controls::ControlCount] = {0.2f, 0.3f, 0.4f, 0.7f, 0.6f, 0.7f};
        controls.Initialize(inputs);
        controls.Update(inputs, true);
        inputs[Controls::Mix] = 0.95f;
        controls.Update(inputs, true);
        controls.Update(inputs, false);
        for (int i = 0; i < 4; ++i)
            controls.CycleMode(inputs);
        controls.Update(inputs, true);
        inputs[Controls::Blur] = 0.9f;
        controls.Update(inputs, true);
        controls.Update(inputs, false);
        inputs[Controls::Mix] = 0.1f;
        controls.Update(inputs, false);
        controls.CycleMode(inputs);
        inputs[Controls::Mix] = 1.0f;
        controls.Update(inputs, false);
        inputs[Controls::Mix] = 0.1f;
        controls.Update(inputs, false);
        Require(!Near(controls.GetChannel(0).grainOverlap, config.overlap)
                    && !Near(controls.GetChannel(1).grainOverlap, config.overlap),
                "both channels have edited options before reset");
        controls.CycleMode(inputs);
        for (int i = 0; i < page; ++i)
            controls.CycleMode(inputs);
        const auto mode = controls.GetMode();
        const float leftMonitor = controls.GetChannel(0).controls[Controls::Mix];
        const float rightMonitor = controls.GetChannel(1).controls[Controls::Mix];
        const float leftLoop = controls.GetChannel(0).controls[Controls::Atmosphere];
        const float rightLoop = controls.GetChannel(1).controls[Controls::Atmosphere];
        const float leftRecord = controls.GetChannel(0).inputRecordLevel;
        const float rightRecord = controls.GetChannel(1).inputRecordLevel;
        controls.Update(inputs, true);
        controls.ResetGranularSettings(inputs);
        Require(controls.GetMode() == mode
                    && controls.GetBlurSpeedMode() == Controls::BlurSpeedMode::Continuous
                    && controls.GetWindowUpdateMode() == Controls::WindowUpdateMode::Smooth,
                "reset retains page and restores playback modes");
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            const auto& c = controls.GetChannel(channel);
            Require(Near(c.controls[Controls::Warp], 0.0f)
                        && Near(c.controls[Controls::Time], 1.0f)
                        && Near(Controls::MapGranularSpeed(c.controls[Controls::Blur]), 1.0f)
                        && Near(Controls::MapGranularPitchRatio(c.controls[Controls::Reflect]), 1.0f)
                        && Near(c.grainDurationMs, 321.0f)
                        && Near(c.grainDurationVariationPercent, 40.0f)
                        && Near(c.grainDurationChancePercent, 80.0f)
                        && Near(c.positionSpreadMs, 123.0f)
                        && !c.positionSpreadUsesLoopFraction
                        && Near(c.positionSpreadChancePercent, 70.0f)
                        && !c.grainAlignmentEnabled
                        && Near(c.grainOverlap, 0.25f)
                        && Near(c.grainOverlapJitterPercent, 50.0f)
                        && Near(c.pitchSpreadSemitones, 4.0f)
                        && Near(c.pitchSpreadChancePercent, 30.0f)
                        && Near(c.grainVolumeSpreadPercent, 25.0f)
                        && c.grainInterpolation == 2 && c.grainWindowShape == 6
                        && Near(c.minFrequencyHz, 40.0f)
                        && Near(c.maxFrequencyHz, 15000.0f),
                    "reset restores unity playback and configured options to both channels");
        }
        controls.Update(inputs, true);
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[Controls::Mix], leftMonitor)
                    && Near(controls.GetChannel(1).controls[Controls::Mix], rightMonitor)
                    && Near(controls.GetChannel(0).controls[Controls::Atmosphere], leftLoop)
                    && Near(controls.GetChannel(1).controls[Controls::Atmosphere], rightLoop)
                    && Near(controls.GetChannel(0).inputRecordLevel, leftRecord)
                    && Near(controls.GetChannel(1).inputRecordLevel, rightRecord)
                    && Near(controls.GetChannel(0).controls[Controls::Warp], 0.0f)
                    && Near(controls.GetChannel(1).controls[Controls::Time], 1.0f),
                "levels and reset playback values survive Shift release");
        inputs[Controls::Warp] = 0.3f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[Controls::Warp],
                     page == 0 || page == 1 ? 0.3f : 0.0f)
                    && Near(controls.GetChannel(1).controls[Controls::Warp],
                            page == 0 || page == 2 ? 0.3f : 0.0f),
                "movement after reset activates the selected page");
    }
}

void TestStartup()
{
    using aurora::dsp::BootUsbWait;
    BootUsbWait absent;
    Require(absent.ShouldWait(0, false, false)
                && absent.ShouldWait(499, false, false)
                && !absent.ShouldWait(500, false, false),
            "absent USB drive exits after detection window");
    BootUsbWait present;
    Require(present.ShouldWait(300, true, false)
                && present.ShouldWait(501, false, false)
                && present.ShouldWait(2499, true, false)
                && !present.ShouldWait(2500, true, false),
            "detected USB drive gets full enumeration timeout");
    BootUsbWait ready;
    Require(!ready.ShouldWait(100, true, true), "ready USB drive proceeds immediately");

    constexpr std::size_t mute = 480;
    constexpr std::size_t fade = 2400;
    std::vector<float> left(mute + fade + 5, 1.0f);
    std::vector<float> right(left.size(), -0.5f);
    aurora::dsp::StartupAudioFade startup(48000);
    startup.Process(left.data(), right.data(), 97);
    startup.Process(left.data() + 97, right.data() + 97, 1400);
    startup.Process(left.data() + 1497, right.data() + 1497, left.size() - 1497);
    Require(left[mute - 1] == 0.0f && left[mute] == 0.0f
                && Near(left[mute + fade / 2], 0.5f)
                && Near(right[mute + fade / 2], -0.25f)
                && Near(left[mute + fade - 1], 1.0f - 1.0f / fade)
                && left[mute + fade] == 1.0f && right[mute + fade] == -0.5f,
            "startup mute and fade are continuous across blocks and stereo matched");
    float resumedLeft = 0.75f, resumedRight = -0.75f;
    startup.Process(&resumedLeft, &resumedRight, 1);
    Require(resumedLeft == 0.75f && resumedRight == -0.75f,
            "startup fade leaves subsequent audio untouched");
}

void TestUnityPitchContinuity()
{
    constexpr std::size_t sampleRate = 48000;
    constexpr float pi = 3.14159265358979323846f;
    std::vector<float> loop(sampleRate);
    for (std::size_t frame = 0; frame < loop.size(); ++frame)
        loop[frame] = 0.5f * std::sin(
            2.0f * pi * 440.0f * static_cast<float>(frame)
            / static_cast<float>(sampleRate));

    aurora::dsp::GranularVoice voice;
    Require(voice.Initialize(sampleRate), "granular voice initializes");
    float phase = 0.0f;
    std::vector<float> output(sampleRate / 2);
    for (auto& sample : output)
        sample = voice.Process(loop.data(),
                               loop.size(),
                               0.0f,
                               static_cast<float>(loop.size()),
                               phase,
                               1.0f,
                               1.0f);

    const std::size_t measureStart = 5000;
    std::size_t crossings = 0;
    float energy = 0.0f;
    for (std::size_t frame = measureStart; frame < output.size(); ++frame)
    {
        energy += output[frame] * output[frame];
        if (output[frame - 1] <= 0.0f && output[frame] > 0.0f)
            ++crossings;
    }
    const float measuredFrequency =
        static_cast<float>(crossings) * static_cast<float>(sampleRate)
        / static_cast<float>(output.size() - measureStart);
    const float rms = std::sqrt(
        energy / static_cast<float>(output.size() - measureStart));
    Require(measuredFrequency > 430.0f && measuredFrequency < 450.0f,
            "unity-pitch grains retain recorded loop frequency");
    Require(rms > 0.25f && rms < 0.45f,
            "overlapping Hann grains maintain steady output level");
}

void TestPitchAndSpeedAreIndependent()
{
    constexpr std::size_t sampleRate = 48000;
    constexpr float pi = 3.14159265358979323846f;
    std::vector<float> loop(sampleRate);
    for (std::size_t frame = 0; frame < loop.size(); ++frame)
        loop[frame] = 0.5f * std::sin(
            2.0f * pi * 440.0f * static_cast<float>(frame)
            / static_cast<float>(sampleRate));

    aurora::dsp::GranularVoice voice;
    Require(voice.Initialize(sampleRate), "granular voice initializes");
    float phase = 0.5f;
    std::vector<float> output(sampleRate / 2);
    for (auto& sample : output)
        sample = voice.Process(loop.data(),
                               loop.size(),
                               0.0f,
                               static_cast<float>(loop.size()),
                               phase,
                               -1.0f,
                               2.0f);

    std::size_t crossings = 0;
    for (std::size_t frame = 5000; frame < output.size(); ++frame)
        if (output[frame - 1] <= 0.0f && output[frame] > 0.0f)
            ++crossings;
    const float measuredFrequency =
        static_cast<float>(crossings) * static_cast<float>(sampleRate)
        / static_cast<float>(output.size() - 5000);
    Require(measuredFrequency > 850.0f && measuredFrequency < 910.0f,
            "pitch ratio changes grain rate independently of scan speed");
    Require(phase < 0.5f,
            "negative speed moves the grain launch position backward");

    phase = 0.2f;
    for (std::size_t frame = 0; frame < sampleRate / 5; ++frame)
        voice.Process(loop.data(),
                     loop.size(),
                     0.0f,
                     static_cast<float>(loop.size()),
                     phase,
                     -4.0f,
                     1.0f);
    Require(Near(phase, 0.4f, 0.001f),
            "granular scan reaches four-times reverse speed");
}

void TestGranularConfig()
{
    using Config = aurora::dsp::GranularConfig;
    Config config;
    Require(config.Parse("{\"settings\":{\"grain-duration-ms\":90,"
                         "\"overlap\":3,\"interpolation\":1,\"window-shape\":2,"
                         "\"min-frequency-hz\":200,\"max-frequency-hz\":8000,"
                         "\"grain-duration-variation-percent\":50}}")
                && Near(config.grainDurationMs, 90.0f)
                && Near(config.overlap, 3.0f)
                && config.interpolation == 1 && config.windowShape == 2
                && Near(config.minFrequencyHz, 200.0f)
                && Near(config.maxFrequencyHz, 8000.0f)
                && Near(config.grainDurationVariationPercent, 50.0f),
            "configuration reads all quality options");
    const char* invalid[] = {
        "{\"settings\":{\"grain-duration-ms\":1000.01}}",
        "{\"settings\":{\"grain-duration-variation-percent\":-1}}",
        "{\"settings\":{\"grain-duration-variation-percent\":101}}",
        ("{\"settings\":{\"grain-duration-variation-percent\":0,"
         "\"grain-duration-variation-percent\":1}}"),
        "{\"settings\":{\"overlap\":5.01}}",
        "{\"settings\":{\"grain-duration-chance-percent\":101}}",
        "{\"settings\":{\"position-spread-chance-percent\":-1}}",
        "{\"settings\":{\"overlap-jitter-percent\":101}}",
        "{\"settings\":{\"interpolation\":1.5}}",
        "{\"settings\":{\"window-shape\":8}}",
        "{\"settings\":{\"min-frequency-hz\":-1}}",
        "{\"settings\":{\"max-frequency-hz\":24000}}",
        "{\"settings\":{\"min-frequency-hz\":1000,\"max-frequency-hz\":1000}}",
        "{\"settings\":{\"min-frequency-hz\":2000,\"max-frequency-hz\":1000}}",
        "{\"settings\":{\"min-frequency-hz\":10,\"min-frequency-hz\":20}}",
        "{\"settings\":{\"overlap\":2,\"overlap\":1}}",
        "{\"settings\":{\"overlap\":2,}}",
        "{\"settings\":{\"overlap\":2e}}",
        "{\"settings\":{\"unknown\":2}}",
        "{\"settings\":{\"overlap\":2}} trailing"
    };
    for (const char* text : invalid)
    {
        Require(!config.Parse(text), "invalid configuration is rejected");
        Require(Near(config.grainDurationMs, 90.0f) && config.interpolation == 1,
                "rejected configuration does not partially change settings");
    }
    Require(config.Parse("{\"settings\":{}}")
                && Near(config.grainDurationMs, 60.0f)
                && Near(config.overlap, 2.0f)
                && Near(config.grainDurationVariationPercent, 0.0f)
                && config.interpolation == 0 && config.windowShape == 0
                && config.minFrequencyHz == 0.0f && config.maxFrequencyHz == 0.0f,
            "missing settings use defaults");
}

void TestGrainDurationControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    Require(Near(Controls::MapPositionSpreadLoopFraction(0.0f), 0.0f)
                && Near(Controls::MapPositionSpreadLoopFraction(0.25f), 0.015625f)
                && Near(Controls::MapPositionSpreadLoopFraction(0.5f), 0.125f)
                && Near(Controls::MapPositionSpreadLoopFraction(1.0f), 1.0f),
            "scatter knob maps zero to full loop with fine low-end control");
    aurora::dsp::GranularConfig config;
    config.grainDurationMs = 75.0f;
    config.grainDurationVariationPercent = 30.0f;
    config.grainDurationChancePercent = 70.0f;
    Require(Near(Controls::MapGrainDuration(0.0f), 5.0f)
                && Near(Controls::MapGrainDuration(0.5f), std::sqrt(5000.0f), 0.001f)
                && Near(Controls::MapGrainDuration(1.0f), 1000.0f, 0.001f)
                && Near(Controls::GrainDurationPickup(5.0f), 0.0f)
                && Near(Controls::GrainDurationPickup(1000.0f), 1.0f),
            "grain duration control reaches five to one thousand milliseconds");
    Controls controls;
    controls.SetGranularDefaults(config);
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    controls.Initialize(inputs);
    for (int i = 0; i < 4; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainDurationMs, 75.0f)
                && Near(controls.GetChannel(1).grainDurationMs, 75.0f),
            "options begin at USB duration and wait for pickup");
    inputs[Controls::Warp] = 0.7f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainDurationMs, Controls::MapGrainDuration(0.7f))
                && Near(controls.GetChannel(1).grainDurationMs, 75.0f),
            "Warp changes only left base duration");
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainDurationVariationPercent, 30.0f)
                && Near(controls.GetChannel(0).grainDurationChancePercent, 70.0f),
            "shift press preserves independently configured variation and chance");
    inputs[Controls::Warp] = 0.2f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainDurationVariationPercent, 20.0f)
                && Near(controls.GetChannel(0).grainDurationChancePercent, 20.0f)
                && Near(controls.GetChannel(1).grainDurationVariationPercent, 30.0f)
                && Near(controls.GetChannel(1).grainDurationChancePercent, 70.0f)
                && controls.ShiftActionTriggeredThisUpdate(),
            "shifted pickup changes both variation and chance only on left");
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainDurationMs, Controls::MapGrainDuration(0.7f)),
            "releasing Shift does not jump base duration");
    controls.CycleMode(inputs);
    inputs[Controls::Warp] = 0.0f;
    controls.Update(inputs, false);
    inputs[Controls::Warp] = 0.9f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).grainDurationMs, Controls::MapGrainDuration(0.9f))
                && Near(controls.GetChannel(0).grainDurationMs, Controls::MapGrainDuration(0.7f)),
            "right screen uses independent duration and pickup");
    inputs[Controls::Warp] = 1.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).grainDurationMs, 1000.0f, 0.001f),
            "Warp reaches one second");
    inputs[Controls::Warp] = 0.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).grainDurationMs, 5.0f),
            "Warp reaches five milliseconds");

    Controls shortDuration;
    config.grainDurationMs = 2.0f;
    shortDuration.SetGranularDefaults(config);
    shortDuration.SetGranularControlsEnabled(true);
    inputs[Controls::Warp] = 0.0f;
    shortDuration.Initialize(inputs);
    for (int i = 0; i < 4; ++i)
        shortDuration.CycleMode(inputs);
    shortDuration.Update(inputs, false);
    Require(Near(shortDuration.GetChannel(0).grainDurationMs, 2.0f),
            "entering options preserves configured duration below knob range");
    inputs[Controls::Warp] = 0.03f;
    shortDuration.Update(inputs, false);
    Require(shortDuration.GetChannel(0).grainDurationMs >= 5.0f,
            "moving Warp picks up duration below knob range at minimum");
}

void TestPositionControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    aurora::dsp::GranularConfig config;
    Require(config.Parse("{\"settings\":{\"position-spread-ms\":25,"
                         "\"position-spread-chance-percent\":0,"
                         "\"grain-alignment-ms\":2}}")
                && Near(config.positionSpreadMs, 25.0f)
                && Near(config.grainAlignmentMs, 2.0f),
            "position configuration parses");
    Require(!config.Parse("{\"settings\":{\"position-spread-ms\":251}}")
                && !config.Parse("{\"settings\":{\"grain-alignment-ms\":10.1}}")
                && !config.Parse("{\"settings\":{\"grain-alignment-ms\":-1}}")
                && !config.Parse("{\"settings\":{\"position-spread-ms\":1,"
                                 "\"position-spread-ms\":2}}"),
            "invalid position settings are rejected");
    Controls controls;
    controls.SetGranularDefaults(config);
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.0f, 0.5f, 0.5f, 0.5f};
    controls.Initialize(inputs);
    for (int i = 0; i < 4; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).positionSpreadMs, 25.0f),
            "spread waits for pickup");
    inputs[Controls::Blur] = 0.4f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).positionSpreadChancePercent, 40.0f)
                && Near(controls.GetChannel(1).positionSpreadChancePercent, 0.0f),
            "spread pickup updates only left channel");
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainAlignmentMs, 2.0f),
            "shift alone preserves alignment");
    inputs[Controls::Blur] = 0.1f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).positionSpreadMs, 25.0f)
                && controls.GetChannel(0).positionSpreadUsesLoopFraction
                && Near(controls.GetChannel(0).positionSpreadLoopFraction, 0.001f)
                && Near(controls.GetChannel(1).positionSpreadMs, 25.0f)
                && !controls.GetChannel(1).positionSpreadUsesLoopFraction
                && controls.ShiftActionTriggeredThisUpdate(),
            "shifted spread pickup consumes shift");
    inputs[Controls::Blur] = 0.8f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).positionSpreadLoopFraction, 0.512f)
                && Near(controls.GetChannel(1).positionSpreadMs, 25.0f),
            "shifted spread range is independent");
    inputs[Controls::Blur] = 1.0f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).positionSpreadLoopFraction, 1.0f),
            "shifted spread reaches the whole recorded loop");
    inputs[Controls::Blur] = 0.0f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).positionSpreadLoopFraction, 0.0f),
            "shifted spread reaches zero");
    inputs[Controls::Blur] = 0.8f;
    controls.Update(inputs, true);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).positionSpreadChancePercent, 40.0f),
            "releasing shift does not jump spread");
    inputs[Controls::Blur] = 0.4f;
    controls.Update(inputs, false);
    inputs[Controls::Blur] = 0.53f;
    controls.Update(inputs, false);
    Require(!controls.GetChannel(0).grainAlignmentEnabled, "alignment turns off above noon");
    inputs[Controls::Blur] = 0.50f;
    controls.Update(inputs, false);
    Require(!controls.GetChannel(0).grainAlignmentEnabled, "alignment hysteresis holds");
    inputs[Controls::Blur] = 0.47f;
    controls.Update(inputs, false);
    Require(controls.GetChannel(0).grainAlignmentEnabled, "alignment returns below noon");
    controls.CycleMode(inputs);
    inputs[Controls::Blur] = 0.0f;
    controls.Update(inputs, false);
    inputs[Controls::Blur] = 1.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).positionSpreadChancePercent, 100.0f)
                && Near(controls.GetChannel(0).positionSpreadLoopFraction, 0.512f),
            "right screen independently reaches maximum spread");
}

void TestOverlapAndInterpolationControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    aurora::dsp::GranularConfig config;
    config.overlap = 2.4f;
    config.interpolation = 1;
    Controls controls;
    controls.SetGranularDefaults(config);
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.1f};
    controls.Initialize(inputs);
    for (int i = 0; i < 4; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainOverlap, 2.4f)
                && controls.GetChannel(0).grainInterpolation == 1,
            "options begin with configured overlap and interpolation");
    inputs[Controls::Mix] = 0.5f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainOverlap, Controls::MapGrainOverlap(0.5f)),
            "overlap jumps on movement");
    inputs[Controls::Mix] = 0.95f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainOverlap, Controls::MapGrainOverlap(0.95f))
                && Near(controls.GetChannel(1).grainOverlap, 2.4f),
            "overlap pickup updates only left channel");
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainInterpolation == 1,
            "holding Shift alone preserves interpolation");
    inputs[Controls::Mix] = 0.0f;
    controls.Update(inputs, true);
    inputs[Controls::Mix] = 0.1f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainOverlapJitterPercent, 10.0f)
                && controls.GetChannel(0).grainInterpolation == 1
                && controls.GetChannel(1).grainInterpolation == 1
                && controls.ShiftActionTriggeredThisUpdate(),
            "shifted pickup changes jitter without changing interpolation");
    inputs[Controls::Mix] = 0.4f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainOverlapJitterPercent, 40.0f),
            "middle range sets jitter");
    inputs[Controls::Mix] = 0.71f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainOverlapJitterPercent, 71.0f),
            "upper range sets jitter");
    inputs[Controls::Mix] = 0.65f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainInterpolation == 1,
            "interpolation remains config-only");
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainOverlap, Controls::MapGrainOverlap(0.95f)),
            "releasing Shift does not jump overlap");
    controls.CycleMode(inputs);
    inputs[Controls::Mix] = 1.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).grainOverlap, 5.0f)
                && Near(controls.GetChannel(0).grainOverlap, Controls::MapGrainOverlap(0.95f)),
            "right screen independently reaches maximum overlap");
    inputs[Controls::Mix] = 0.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).grainOverlap, 0.05f),
            "minimum overlap is reachable");
}

void TestPitchControlsAndDetection()
{
    using Controls = aurora::dsp::KarmaControlState;
    using Pitch = aurora::dsp::GrainPitch;
    aurora::dsp::GranularConfig config;
    Require(config.Parse("{\"settings\":{\"pitch-spread-semitones\":36,"
                         "\"pitch-spread-chance-percent\":75,"
                         "\"pitch-root\":2,\"pitch-scale\":2}}")
                && Near(config.pitchSpreadSemitones, 36.0f)
                && Near(config.pitchSpreadChancePercent, 75.0f)
                && config.pitchRoot == 2 && config.pitchScale == 2,
            "pitch range, chance, root, and scale parse");
    for (const char* text : {
             "{\"settings\":{\"pitch-root\":12}}",
             "{\"settings\":{\"pitch-root\":1.5}}",
             "{\"settings\":{\"pitch-scale\":5}}",
             "{\"settings\":{\"pitch-spread-semitones\":36.1}}",
             "{\"settings\":{\"pitch-spread-chance-percent\":101}}",
             "{\"settings\":{\"stereo-spread-percent\":1}}"})
        Require(!config.Parse(text) && config.pitchRoot == 2,
                "invalid pitch and unsupported legacy stereo settings are rejected");
    aurora::dsp::GranularConfig legacy;
    Require(legacy.Parse("{\"settings\":{\"pitch-spread-semitones\":6,"
                         "\"stereo-spread-percent\":0}}")
                && Near(legacy.pitchSpreadChancePercent, 50.0f),
            "legacy pitch chance is derived and zero stereo setting accepted");

    Controls controls;
    controls.SetGranularDefaults(config);
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.5f, 0.1f, 0.5f, 0.5f, 0.5f, 0.5f};
    controls.Initialize(inputs);
    for (int i = 0; i < 4; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    inputs[Controls::Time] = 0.5f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).pitchSpreadChancePercent, 50.0f)
                && Near(controls.GetChannel(1).pitchSpreadChancePercent, 75.0f)
                && Near(controls.GetChannel(0).pitchSpreadSemitones, 36.0f),
            "Opts L Time changes pitch chance independently");
    controls.Update(inputs, true);
    inputs[Controls::Time] = 0.25f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).pitchSpreadSemitones, 9.0f)
                && Near(controls.GetChannel(1).pitchSpreadSemitones, 36.0f)
                && Near(controls.GetChannel(0).pitchSpreadChancePercent, 50.0f),
            "Opts L Shift+Time changes semitone range independently");

    for (int scale = 0; scale < 5; ++scale)
        for (int root = 0; root < 12; ++root)
            for (int midi = 35; midi < 85; ++midi)
                for (int n = 0; n < 20; ++n)
                {
                    const int offset = Pitch::SelectOffset(midi, root, scale, 36,
                                                           static_cast<float>(n) / 19.0f);
                    Require(offset >= -36 && offset <= 36 && offset != 0
                                && Pitch::InScale(midi + offset, root, scale),
                            "selected notes remain within range and in scale");
                }
    Require(Pitch::InScale(60, 0, 1) && Pitch::InScale(64, 0, 1)
                && !Pitch::InScale(63, 0, 1)
                && Pitch::InScale(63, 0, 2) && !Pitch::InScale(64, 0, 2)
                && Pitch::InScale(69, 0, 3) && !Pitch::InScale(65, 0, 3)
                && Pitch::InScale(70, 0, 4) && !Pitch::InScale(64, 0, 4),
            "scale masks implement C major, minor, and pentatonics");
    constexpr float pi = 3.14159265358979323846f;
    std::vector<float> loop(48000);
    for (float frequency : {40.0f, 41.2034f, 55.0f, 110.0f, 220.0f, 440.0f,
                            880.0f, 1760.0f, 2000.0f})
    {
        for (std::size_t i = 0; i < loop.size(); ++i)
            loop[i] = std::sin(2.0f * pi * frequency * i / 48000.0f);
        const int expected = static_cast<int>(std::floor(
            69.0f + 12.0f * std::log2(frequency / 440.0f) + 0.5f));
        const int detected = Pitch::DetectMidi(loop.data(), loop.size(), 0, loop.size(),
                                                6000, 48000, 1.0f);
        Require(detected == expected,
                "pitch detector estimates monophonic sine across bass and treble");
    }
    std::fill(loop.begin(), loop.end(), 0.0f);
    Require(Pitch::DetectMidi(loop.data(), loop.size(), 0, 240, 239, 48000, 1.0f) == 69,
            "silent short window uses bounded A4 fallback across wrap");
    for (std::size_t i = 0; i < loop.size(); ++i)
        loop[i] = std::sin(2.0f * pi * 261.6256f * i / 48000.0f);
    Require(Pitch::DetectMidi(loop.data(), loop.size(), 0, loop.size(),
                              0, 48000, 2.0f) == 72,
            "pitch detection accounts for main pitch ratio");
    aurora::dsp::GranularConfig pitchConfig;
    pitchConfig.grainAlignmentMs = 0.0f;
    pitchConfig.grainDurationMs = 500.0f;
    pitchConfig.overlap = 1.0f;
    pitchConfig.pitchScale = 1;
    pitchConfig.pitchRoot = 0;
    pitchConfig.pitchSpreadSemitones = 1.0f;
    pitchConfig.pitchSpreadChancePercent = 100.0f;
    aurora::dsp::GranularVoice pitched, reference;
    Require(pitched.Initialize(48000, pitchConfig), "scale pitch voice initializes");
    pitchConfig.pitchSpreadChancePercent = 0.0f;
    Require(reference.Initialize(48000, pitchConfig), "scale pitch reference initializes");
    float a = 0.0f, b = 0.0f;
    const float expectedRatio = std::pow(2.0f, -1.0f / 12.0f);
    for (int i = 0; i < 5000; ++i)
    {
        float opposite = -1.0f;
        const float actual = pitched.Process(loop.data(), loop.size(), 0, loop.size(),
                                             a, 0, 1, &opposite);
        const float expected = reference.Process(loop.data(), loop.size(), 0, loop.size(),
                                                  b, 0, expectedRatio);
        Require(Near(actual, expected, 0.00001f) && opposite == 0.0f,
                "grain detection chooses B within one semitone of C for C major");
        if (i == 500)
            pitched.SetPitchSpread(0.0f, 0.0f);
    }
}

void TestStereoSparseOverlapRouting()
{
    using Controls = aurora::dsp::KarmaControlState;
    using Looper = aurora::dsp::StereoLooper;
    constexpr std::size_t frames = 48000;
    std::vector<float> leftBuffer(frames), rightBuffer(frames);
    Looper looper;
    Require(looper.Initialize(leftBuffer.data(), rightBuffer.data(), frames, frames)
                && looper.InitializeGranular(48000),
            "sparse stereo looper initializes");
    std::fill(leftBuffer.begin(), leftBuffer.end(), 0.5f);
    std::fill(rightBuffer.begin(), rightBuffer.end(), 0.5f);
    looper.SetGranularEnabled(true);

    Controls controls;
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.1f};
    controls.Initialize(inputs);
    for (int i = 0; i < 4; ++i)
        controls.CycleMode(inputs);
    inputs[Controls::Mix] = 1.0f;
    controls.Update(inputs, false);
    inputs[Controls::Mix] = 0.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainOverlap, 0.05f)
                && Near(controls.GetChannel(1).grainOverlap, 2.0f),
            "left options pickup changes only left overlap");
    for (std::size_t channel = 0; channel < 2; ++channel)
    {
        const auto& c = controls.GetChannel(channel);
        looper.SetGranularOverlapAndInterpolation(channel, c.grainOverlap,
                                                  c.grainInterpolation,
                                                  c.grainOverlapJitterPercent);
    }

    std::vector<float> input(frames, 0.0f), leftOutput(frames), rightOutput(frames);
    Looper::ChannelParameters left;
    left.inputMonitorLevel = 0.0f;
    auto right = left;
    right.pan = 1.0f;
    looper.ProcessBlock(input.data(), input.data(), leftOutput.data(), rightOutput.data(),
                        frames, left, right);
    std::size_t leftSilence = 0, rightSilence = 0;
    for (std::size_t i = 10000; i < frames; ++i)
    {
        leftSilence += std::fabs(leftOutput[i]) < 0.00001f;
        rightSilence += std::fabs(rightOutput[i]) < 0.00001f;
    }
    Require(leftSilence > 30000 && rightSilence < 10,
            "left sparse overlap reaches left output independently of right");

    std::fill(input.begin(), input.end(), 0.25f);
    left.inputMonitorLevel = 1.0f;
    looper.ProcessBlock(input.data(), input.data(), leftOutput.data(), rightOutput.data(),
                        frames, left, right);
    std::size_t monitoredGap = 0;
    for (float sample : leftOutput)
        monitoredGap += Near(sample, 0.25f, 0.00001f);
    Require(monitoredGap > 30000, "live input remains audible in left grain gaps");
}

void TestVolumeAndWindowControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    aurora::dsp::GranularConfig config;
    Require(config.Parse("{\"settings\":{\"grain-volume-spread-percent\":25,"
                         "\"window-shape\":1}}")
                && Near(config.grainVolumeSpreadPercent, 25.0f)
                && config.windowShape == 1,
            "volume and window configuration parses");
    const char* invalid[] = {
        "{\"settings\":{\"grain-volume-spread-percent\":-0.1}}",
        "{\"settings\":{\"grain-volume-spread-percent\":100.1}}",
        ("{\"settings\":{\"grain-volume-spread-percent\":1,"
         "\"grain-volume-spread-percent\":2}}"),
        "{\"settings\":{\"window-shape\":1.5}}"
    };
    for (const char* text : invalid)
        Require(!config.Parse(text) && Near(config.grainVolumeSpreadPercent, 25.0f)
                    && config.windowShape == 1,
                "invalid settings leave volume and window config unchanged");
    aurora::dsp::GranularConfig bounds;
    Require(bounds.Parse("{\"settings\":{\"grain-volume-spread-percent\":100}}")
                && Near(bounds.grainVolumeSpreadPercent, 100.0f)
                && bounds.Parse("{\"settings\":{}}")
                && Near(bounds.grainVolumeSpreadPercent, 0.0f),
            "volume spread maximum and omitted default parse");

    Controls controls;
    controls.SetGranularDefaults(config);
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.1f, 0.5f, 0.5f};
    controls.Initialize(inputs);
    for (int i = 0; i < 4; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    inputs[Controls::Reflect] = 0.2f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainVolumeSpreadPercent, 20.0f),
            "volume jumps on movement");
    inputs[Controls::Reflect] = 0.6f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainVolumeSpreadPercent, 60.0f)
                && Near(controls.GetChannel(1).grainVolumeSpreadPercent, 25.0f)
                && Near(controls.GetChannel(0).controls[Controls::Reflect], 0.1f),
            "volume pickup changes only left without changing pitch");
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainWindowShape == 1,
            "Shift alone preserves window shape");
    inputs[Controls::Reflect] = 0.18f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainWindowShape == 1
                && controls.ShiftActionTriggeredThisUpdate(),
            "window pickup consumes Shift and retains current shape");
    inputs[Controls::Reflect] = 0.05f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainWindowShape == 0
                && controls.GetChannel(1).grainWindowShape == 1,
            "lower region selects Hann on left only");
    inputs[Controls::Reflect] = 0.13f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainWindowShape == 0,
            "lower boundary has hysteresis");
    inputs[Controls::Reflect] = 0.2f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainWindowShape == 1,
            "triangle selected after boundary");
    inputs[Controls::Reflect] = 1.0f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainWindowShape == 7,
            "upper region selects square window");
    inputs[Controls::Reflect] = 0.87f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainWindowShape == 7,
            "upper boundary has hysteresis");
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainVolumeSpreadPercent, 60.0f),
            "Shift release does not change volume");
    controls.CycleMode(inputs);
    inputs[Controls::Reflect] = 0.0f;
    controls.Update(inputs, false);
    inputs[Controls::Reflect] = 1.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).grainVolumeSpreadPercent, 100.0f)
                && Near(controls.GetChannel(0).grainVolumeSpreadPercent, 60.0f),
            "right volume reaches maximum independently");
    controls.Update(inputs, true);
    inputs[Controls::Reflect] = 0.0f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(1).grainWindowShape == 0
                && controls.GetChannel(0).grainWindowShape == 7,
            "right window pickup is independent");

    for (int shape = 0; shape < 8; ++shape)
    {
        Controls pickup;
        config.windowShape = shape;
        pickup.SetGranularDefaults(config);
        pickup.SetGranularControlsEnabled(true);
        float values[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.95f, 0.5f, 0.5f};
        pickup.Initialize(values);
        for (int i = 0; i < 4; ++i)
            pickup.CycleMode(values);
        pickup.Update(values, false);
        pickup.Update(values, true);
        values[Controls::Reflect] = (static_cast<float>(shape) + 0.5f) / 8.0f;
        pickup.Update(values, true);
        Require(pickup.GetChannel(0).grainWindowShape == shape,
                "each shape pickup target preserves selected shape");
        values[Controls::Reflect] = shape == 7 ? 0.0f : 1.0f;
        pickup.Update(values, true);
        Require(pickup.GetChannel(0).grainWindowShape == (shape == 7 ? 0 : 7),
                "each shape pickup unlocks subsequent selection");
    }
}

void TestLiveVolumeAndWindow()
{
    using Voice = aurora::dsp::GranularVoice;
    std::vector<float> loop(48000, 0.5f);
    aurora::dsp::GranularConfig config;
    config.grainDurationMs = 500.0f;
    config.overlap = 1.0f;
    Voice changed, baseline;
    Require(changed.Initialize(48000, config) && baseline.Initialize(48000, config),
            "live window voices initialize");
    float a = 0.0f, b = 0.0f;
    changed.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1);
    baseline.Process(loop.data(), loop.size(), 0, loop.size(), b, 0, 1);
    changed.SetVolumeAndWindow(100.0f, 2);
    for (int i = 1; i < 24000; ++i)
    {
        const float actual = changed.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1);
        const float expected = baseline.Process(loop.data(), loop.size(), 0, loop.size(), b, 0, 1);
        Require(Near(actual, expected, 0.00001f),
                "active grain retains its window and volume");
    }
    config.windowShape = 2;
    config.grainVolumeSpreadPercent = 100.0f;
    Voice target;
    Require(target.Initialize(48000, config), "new window target initializes");
    float targetPhase = 0.0f;
    for (int i = 0; i < 5000; ++i)
    {
        const float actual = changed.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1);
        const float expected = target.Process(loop.data(), loop.size(), 0, loop.size(),
                                              targetPhase, 0, 1);
        Require(Near(actual, expected, 0.00001f),
                "new grain uses selected window, normalization, and random volume");
    }

    for (int shape = 0; shape < 3; ++shape)
    {
        for (int overlap = 1; overlap <= 3; ++overlap)
        {
            Voice live, configured;
            config.grainDurationMs = 60.0f;
            config.overlap = static_cast<float>(overlap);
            config.windowShape = 0;
            config.grainVolumeSpreadPercent = 0.0f;
            Require(live.Initialize(48000, config), "live window voice initializes");
            config.windowShape = shape;
            Require(configured.Initialize(48000, config), "configured window voice initializes");
            live.SetVolumeAndWindow(0.0f, shape);
            a = b = 0.0f;
            double mean = 0.0;
            for (int i = 0; i < 24000; ++i)
            {
                const float actual = live.Process(loop.data(), loop.size(), 0, loop.size(), a, 1, 1);
                const float expected = configured.Process(loop.data(), loop.size(), 0, loop.size(), b, 1, 1);
                Require(Near(actual, expected, 0.00001f),
                        "live window matches boot window and normalization");
                if (i >= 6000)
                    mean += actual;
            }
            Require(std::fabs(mean / 18000.0 - 0.5) < 0.015,
                    "each window and overlap retains constant-signal mean");
        }
    }

    config.grainDurationMs = 500.0f;
    config.overlap = 1.0f;
    config.windowShape = 0;
    config.grainVolumeSpreadPercent = 100.0f;
    Voice quiet, other, full;
    Require(quiet.Initialize(48000, config) && other.Initialize(48000, config),
            "random volume voices initialize");
    other.SetVolumeSeed(0x68E31DA4u);
    config.grainVolumeSpreadPercent = 0.0f;
    Require(full.Initialize(48000, config), "full volume reference initializes");
    uint32_t seed = 0xB5297A4Du;
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    const bool dropped = static_cast<float>(seed >> 8) * (1.0f / 16777215.0f) < 0.5f;
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    const float gain = dropped ? 0.0f
                     : 1.0f - static_cast<float>(seed >> 8) * (1.0f / 16777215.0f);
    float c = 0.0f;
    a = b = 0.0f;
    double difference = 0.0;
    for (int i = 0; i < 5000; ++i)
    {
        const float q = quiet.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1);
        const float o = other.Process(loop.data(), loop.size(), 0, loop.size(), b, 0, 1);
        const float f = full.Process(loop.data(), loop.size(), 0, loop.size(), c, 0, 1);
        Require(Near(q, f * gain, 0.00001f) && q >= 0.0f && q <= f + 0.00001f,
                "volume spread uniformly attenuates and never boosts a grain");
        difference += std::fabs(q - o);
    }
    Require(difference > 10.0, "channel volume random sequences differ");
}

void TestLiveOverlapAndInterpolation()
{
    constexpr float pi = 3.14159265358979323846f;
    std::vector<float> loop(48000);
    for (std::size_t i = 0; i < loop.size(); ++i)
        loop[i] = std::sin(2.0f * pi * 9000.0f * i / 48000.0f);
    aurora::dsp::GranularConfig config;
    config.grainDurationMs = 500.0f;
    aurora::dsp::GranularVoice baseline, changed;
    Require(baseline.Initialize(48000, config) && changed.Initialize(48000, config),
            "live quality voices initialize");
    float a = 0.0f, b = 0.0f;
    baseline.Process(loop.data(), loop.size(), 0, loop.size(), a, 0.5f, 0.5f);
    changed.Process(loop.data(), loop.size(), 0, loop.size(), b, 0.5f, 0.5f);
    changed.SetOverlapAndInterpolation(3.0f, 1);
    for (int i = 0; i < 4000; ++i)
    {
        const float original = baseline.Process(loop.data(), loop.size(), 0, loop.size(),
                                                a, 0.5f, 0.5f);
        const float updated = changed.Process(loop.data(), loop.size(), 0, loop.size(),
                                              b, 0.5f, 0.5f);
        Require(Near(original, updated, 0.00001f),
                "existing grains retain gain and interpolation after live change");
    }
    double difference = 0.0;
    for (int i = 0; i < 48000; ++i)
    {
        const float original = baseline.Process(loop.data(), loop.size(), 0, loop.size(),
                                                a, 0.5f, 0.5f);
        const float updated = changed.Process(loop.data(), loop.size(), 0, loop.size(),
                                              b, 0.5f, 0.5f);
        difference += std::fabs(original - updated);
    }
    Require(difference > 100.0,
            "new grains use changed overlap and interpolation");

    config.grainDurationMs = 60.0f;
    aurora::dsp::GranularVoice switched, cubic;
    Require(switched.Initialize(48000, config), "switching voice initializes");
    config.interpolation = 1;
    Require(cubic.Initialize(48000, config), "cubic reference initializes");
    float switchedPhase = 0.0f, cubicPhase = 0.0f;
    for (int i = 0; i < 1200; ++i)
    {
        switched.Process(loop.data(), loop.size(), 0, loop.size(), switchedPhase, 0.5f, 0.5f);
        cubic.Process(loop.data(), loop.size(), 0, loop.size(), cubicPhase, 0.5f, 0.5f);
    }
    switched.SetOverlapAndInterpolation(2.0f, 1);
    for (int i = 0; i < 6000; ++i)
    {
        const float actual = switched.Process(loop.data(), loop.size(), 0, loop.size(),
                                              switchedPhase, 0.5f, 0.5f);
        const float expected = cubic.Process(loop.data(), loop.size(), 0, loop.size(),
                                             cubicPhase, 0.5f, 0.5f);
        if (i >= 3000)
            Require(Near(actual, expected, 0.00001f),
                    "all new grains use cubic after old grains finish");
    }

    std::fill(loop.begin(), loop.end(), 0.5f);
    config.grainDurationMs = 60.0f;
    config.interpolation = 0;
    aurora::dsp::GranularVoice level;
    Require(level.Initialize(48000, config), "live overlap level voice initializes");
    level.SetOverlapAndInterpolation(3.0f, 0);
    float phase = 0.0f;
    double mean = 0.0;
    for (int i = 0; i < 30000; ++i)
    {
        const float output = level.Process(loop.data(), loop.size(), 0, loop.size(),
                                           phase, 1.0f, 1.0f);
        if (i >= 6000)
            mean += output;
    }
    Require(std::fabs(mean / 24000.0 - 0.5) < 0.01,
            "live overlap update recalculates launch rate and normalization");
}

void TestPositionAudio()
{
    constexpr float pi = 3.14159265358979323846f;
    std::vector<float> loop(48000);
    for (std::size_t i = 0; i < loop.size(); ++i)
        loop[i] = std::sin(2.0f * pi * 440.0f * i / 48000.0f);
    aurora::dsp::GranularConfig config;
    config.grainAlignmentMs = 0.0f;
    aurora::dsp::GranularVoice baseline, spread, aligned;
    Require(baseline.Initialize(48000, config), "baseline position voice initializes");
    config.positionSpreadMs = 5.0f;
    config.positionSpreadChancePercent = 100.0f;
    Require(spread.Initialize(48000, config), "spread voice initializes");
    config.grainAlignmentMs = 3.0f;
    Require(aligned.Initialize(48000, config), "alignment voice initializes");
    aligned.SetPositionOptions(5.0f, 3.0f, 100.0f);
    float a = 0, b = 0, c = 0;
    double spreadError = 0.0, alignedError = 0.0, changed = 0.0;
    for (int i = 0; i < 24000; ++i)
    {
        const float plain = baseline.Process(loop.data(), loop.size(), 0, loop.size(), a, 1, 1);
        const float random = spread.Process(loop.data(), loop.size(), 0, loop.size(), b, 1, 1);
        const float matched = aligned.Process(loop.data(), loop.size(), 0, loop.size(), c, 1, 1);
        if (i > 5000)
        {
            changed += std::fabs(plain - random);
            spreadError += (plain - random) * (plain - random);
            alignedError += (plain - matched) * (plain - matched);
        }
    }
    Require(changed > 100.0, "position spread alters grain playback");
    Require(alignedError < spreadError,
            "alignment reduces mismatch against unspread reference for a tone");

    aurora::dsp::GranularVoice seededA, seededB;
    config.positionSpreadMs = 250.0f;
    config.grainAlignmentMs = 10.0f;
    Require(seededA.Initialize(48000, config) && seededB.Initialize(48000, config),
            "maximum spread and alignment initialize");
    seededA.SetPositionOptions(250.0f, 10.0f, 100.0f);
    seededB.SetPositionOptions(250.0f, 10.0f, 100.0f);
    seededB.SetPositionSeed(0x9E3779B9u);
    float x = 0.0f, y = 0.0f;
    double stereoDifference = 0.0;
    for (int i = 0; i < 12000; ++i)
    {
        const float left = seededA.Process(loop.data(), loop.size(), 47980, 31, x, 4, 8);
        const float right = seededB.Process(loop.data(), loop.size(), 47980, 31, y, 4, 8);
        Require(std::isfinite(left) && std::isfinite(right),
                "extreme settings wrap safely in a short boundary-crossing window");
        stereoDifference += std::fabs(left - right);
    }
    Require(stereoDifference > 1.0, "channel seeds produce independent grain positions");
}

void TestLoopRelativePositionAudio()
{
    using Voice = aurora::dsp::GranularVoice;
    constexpr float sampleRate = 48000.0f;
    aurora::dsp::GranularConfig config;
    config.grainAlignmentMs = 0.0f;
    config.grainDurationMs = 5.0f;
    config.overlap = 1.0f;
    config.windowShape = 7;
    std::vector<float> loop(96000);
    for (std::size_t i = 0; i < loop.size(); ++i)
        loop[i] = std::sin(static_cast<float>(i) * 0.073f);
    for (float fraction : {0.0f, 0.125f, 1.0f})
    {
        Voice relative, milliseconds;
        Require(relative.Initialize(static_cast<uint32_t>(sampleRate), config)
                    && milliseconds.Initialize(static_cast<uint32_t>(sampleRate), config),
                "loop-relative scatter voices initialize");
        relative.SetPositionOptionsLoopFraction(fraction, 0.0f, 100.0f);
        float relativePhase = 0.25f, msPhase = 0.25f;
        for (std::size_t region : {std::size_t(4800), std::size_t(48000),
                                   std::size_t(96000)})
        {
            milliseconds.SetPositionOptions(fraction * region * 1000.0f / sampleRate,
                                             0.0f, 100.0f);
            for (int i = 0; i < 4000; ++i)
            {
                const float a = relative.Process(loop.data(), region, region * 0.4f, 240,
                                                 relativePhase, 0.0f, 1.0f);
                const float b = milliseconds.Process(loop.data(), region, region * 0.4f, 240,
                                                     msPhase, 0.0f, 1.0f);
                Require(Near(a, b, 0.001f),
                        "loop-relative scatter tracks full recorded length in samples");
            }
        }
    }

    Voice changed;
    Require(changed.Initialize(static_cast<uint32_t>(sampleRate), config),
            "scatter reinitialization voice initializes");
    changed.SetPositionOptionsLoopFraction(1.0f, 0.0f, 100.0f);
    Require(changed.Initialize(static_cast<uint32_t>(sampleRate), config),
            "scatter voice reinitializes with fixed config");
    Voice reference;
    Require(reference.Initialize(static_cast<uint32_t>(sampleRate), config),
            "fixed scatter reference initializes");
    float a = 0.0f, b = 0.0f;
    for (int i = 0; i < 2000; ++i)
        Require(Near(changed.Process(loop.data(), loop.size(), 0, 240, a, 0, 1),
                     reference.Process(loop.data(), loop.size(), 0, 240, b, 0, 1)),
                "reinitialization restores fixed config spread");
}

void TestGrainDurationAudio()
{
    using Voice = aurora::dsp::GranularVoice;
    using Controls = aurora::dsp::KarmaControlState;
    Require(Near(Voice::VaryDuration(60.0f, 50.0f, 0.0f), 30.0f)
                && Near(Voice::VaryDuration(60.0f, 50.0f, 0.5f), 60.0f)
                && Near(Voice::VaryDuration(60.0f, 50.0f, 1.0f), 90.0f)
                && Near(Voice::VaryDuration(60.0f, 100.0f, 0.0f), 2.0f)
                && Near(Voice::VaryDuration(1000.0f, 100.0f, 1.0f), 2000.0f),
            "variation spans the configured range with bounded durations");
    std::vector<float> loop(48000, 0.5f);
    for (float knob : {0.0f, 1.0f})
    {
        aurora::dsp::GranularConfig durationConfig;
        durationConfig.grainAlignmentMs = 0.0f;
        durationConfig.overlap = 0.05f;
        durationConfig.windowShape = 7;
        Voice durationVoice;
        Require(durationVoice.Initialize(48000, durationConfig), "duration endpoint voice initializes");
        durationVoice.SetDuration(Controls::MapGrainDuration(knob), 0.0f);
        float durationPhase = 0.0f;
        const int expectedSamples = knob == 0.0f ? 240 : 48000;
        float middle = 0.0f, nearEnd = 0.0f, afterEnd = 0.0f;
        for (int i = 0; i <= expectedSamples + 128; ++i)
        {
            const float sample = durationVoice.Process(loop.data(), loop.size(), 0,
                                                       loop.size(), durationPhase, 1, 1);
            if (i == expectedSamples / 2)
                middle = sample;
            if (i == expectedSamples - 64)
                nearEnd = sample;
            if (i == expectedSamples + 128)
                afterEnd = sample;
        }
        Require(middle > 0.1f && nearEnd > 0.1f && std::fabs(afterEnd) < 0.00001f,
                "duration knob endpoints produce grains of five milliseconds and one second");
    }
    aurora::dsp::GranularVoice reference;
    aurora::dsp::GranularVoice changed;
    Require(reference.Initialize(48000) && changed.Initialize(48000),
            "duration test voices initialize");
    float phaseA = 0.0f, phaseB = 0.0f;
    reference.Process(loop.data(), loop.size(), 0, loop.size(), phaseA, 1, 1);
    changed.Process(loop.data(), loop.size(), 0, loop.size(), phaseB, 1, 1);
    changed.SetDuration(120.0f, 100.0f);
    for (int i = 0; i < 1000; ++i)
    {
        const float a = reference.Process(loop.data(), loop.size(), 0, loop.size(),
                                          phaseA, 1, 1);
        const float b = changed.Process(loop.data(), loop.size(), 0, loop.size(),
                                        phaseB, 1, 1);
        Require(Near(a, b, 0.0001f),
                "changing duration preserves the existing grain envelope");
    }
    double difference = 0.0;
    for (int i = 0; i < 12000; ++i)
    {
        const float a = reference.Process(loop.data(), loop.size(), 0, loop.size(),
                                          phaseA, 1, 1);
        const float b = changed.Process(loop.data(), loop.size(), 0, loop.size(),
                                        phaseB, 1, 1);
        difference += std::fabs(a - b);
    }
    Require(difference > 10.0, "new grain duration and variation affect playback");

    aurora::dsp::GranularConfig longConfig;
    longConfig.grainDurationMs = 500.0f;
    Voice longVoice;
    Require(longConfig.Parse("{\"settings\":{\"grain-duration-ms\":500}}")
                && longVoice.Initialize(48000, longConfig),
            "500 ms config parses and initializes");
    float longPhase = 0.0f;
    float outputAt100ms = 0.0f;
    for (int i = 0; i <= 4800; ++i)
        outputAt100ms = longVoice.Process(loop.data(), loop.size(), 0, loop.size(),
                                          longPhase, 1, 1);
    Require(outputAt100ms > 0.16f && outputAt100ms < 0.19f,
            "500 ms grain has expected Hann envelope at 100 ms");

    aurora::dsp::GranularConfig extreme;
    extreme.grainDurationMs = 500.0f;
    extreme.grainDurationVariationPercent = 100.0f;
    extreme.overlap = 3.0f;
    Voice busy;
    Require(busy.Initialize(48000, extreme), "extreme duration config initializes");
    float phase = 0.0f;
    double mean = 0.0;
    for (int i = 0; i < 960000; ++i)
    {
        const float value = busy.Process(loop.data(), loop.size(), 0, loop.size(),
                                         phase, 4, 1);
        Require(std::isfinite(value), "extreme duration output stays finite");
        if (i >= 48000)
            mean += value;
    }
    Require(std::fabs(mean / 912000.0 - 0.5) < 0.04,
            "bounded overlap preserves average level at maximum variation and speed");
}

float FilterToneRms(float frequency, float low, float high)
{
    constexpr std::size_t sampleRate = 48000;
    constexpr float pi = 3.14159265358979323846f;
    std::vector<float> loop(sampleRate);
    for (std::size_t i = 0; i < loop.size(); ++i)
        loop[i] = std::sin(2.0f * pi * frequency * i / sampleRate);
    aurora::dsp::GranularConfig config;
    config.minFrequencyHz = low;
    config.maxFrequencyHz = high;
    aurora::dsp::GranularVoice voice;
    Require(voice.Initialize(sampleRate, config), "filter voice initializes");
    float phase = 0.0f;
    double energy = 0.0;
    for (std::size_t i = 0; i < 24000; ++i)
    {
        const float output = voice.Process(loop.data(), loop.size(), 0.0f,
                                           static_cast<float>(loop.size()),
                                           phase, 1.0f, 1.0f);
        if (i >= 6000)
            energy += output * output;
    }
    return static_cast<float>(std::sqrt(energy / 18000.0));
}

void TestGrainFrequencyFilters()
{
    const float lowUnfiltered = FilterToneRms(200.0f, 0.0f, 0.0f);
    const float highUnfiltered = FilterToneRms(8000.0f, 0.0f, 0.0f);
    Require(FilterToneRms(200.0f, 2000.0f, 0.0f) < lowUnfiltered * 0.12f,
            "high-pass filter attenuates bass");
    Require(FilterToneRms(8000.0f, 2000.0f, 0.0f) > highUnfiltered * 0.95f,
            "high-pass filter preserves high frequencies");
    Require(FilterToneRms(8000.0f, 0.0f, 1000.0f) < highUnfiltered * 0.12f,
            "low-pass filter attenuates treble");
    Require(FilterToneRms(200.0f, 0.0f, 1000.0f) > lowUnfiltered * 0.97f,
            "low-pass filter preserves bass");
    const float midUnfiltered = FilterToneRms(1000.0f, 0.0f, 0.0f);
    const float atCutoff = FilterToneRms(1000.0f, 0.0f, 1000.0f);
    Require(atCutoff / midUnfiltered > 0.70f
                && atCutoff / midUnfiltered < 0.72f,
            "cutoff is approximately minus 3 dB");
    const float midBand = FilterToneRms(1000.0f, 200.0f, 8000.0f);
    Require(midBand / midUnfiltered > 0.96f,
            "combined filters preserve mid-band signal");
    aurora::dsp::GranularConfig config;
    config.maxFrequencyHz = 9000.0f;
    aurora::dsp::GranularVoice voice;
    Require(!voice.Initialize(16000, config), "cutoff at or above Nyquist is rejected");
}

void TestCreativeGrainControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    using Voice = aurora::dsp::GranularVoice;
    Require(Near(Controls::MapGrainOverlap(0.0f), 0.05f)
                && Near(Controls::MapGrainOverlap(0.5f), 0.25f)
                && Near(Controls::MapGrainOverlap(1.0f), 5.0f)
                && Near(Controls::GrainOverlapPickup(0.05f), 0.0f)
                && Near(Controls::GrainOverlapPickup(0.25f), 0.5f)
                && Near(Controls::GrainOverlapPickup(5.0f), 1.0f),
            "creative controls reach required ranges and pickup positions");
    aurora::dsp::GranularConfig config;
    Require(config.Parse("{\"settings\":{\"grain-duration-ms\":2,\"overlap\":0.05,"
                         "\"interpolation\":2,\"window-shape\":7}}")
                && config.IsValid()
                && !config.Parse("{\"settings\":{\"grain-duration-ms\":1.99}}")
                && !config.Parse("{\"settings\":{\"overlap\":0.049}}")
                && !config.Parse("{\"settings\":{\"interpolation\":3}}"),
            "creative config accepts endpoints and rejects out of bounds");

    constexpr int sampleRate = 48000;
    constexpr int duration = 960;
    std::vector<float> loop(sampleRate, 0.5f);
    for (float overlap : {0.05f, 0.25f})
    {
        config = aurora::dsp::GranularConfig{};
        config.grainDurationMs = 20.0f;
        config.overlap = overlap;
        config.windowShape = 7;
        Voice voice;
        Require(voice.Initialize(sampleRate, config), "sparse voice initializes");
        float phase = 0.0f;
        const int interval = overlap < 0.1f ? duration * 20 : duration * 4;
        for (int i = 0; i < interval + duration; ++i)
        {
            const float sample = voice.Process(loop.data(), loop.size(), 0, loop.size(),
                                               phase, 1, 1);
            if (i == 0 || (i > duration + 2 && i < interval - 1))
                Require(std::fabs(sample) < 0.00001f, "sparse overlap produces silence");
            if (i == duration / 2 || i == interval + duration / 2)
                Require(sample > 0.49f && sample < 0.53f,
                        "sparse grain level is not boosted by gap length");
        }
    }

    config.overlap = 0.05f;
    Voice transition;
    Require(transition.Initialize(sampleRate, config), "sparse transition initializes");
    float transitionPhase = 0.0f;
    for (int i = 0; i < duration + 40; ++i)
        transition.Process(loop.data(), loop.size(), 0, loop.size(), transitionPhase, 1, 1);
    transition.SetOverlapAndInterpolation(3.0f, 0);
    bool relaunched = false;
    for (int i = 0; i < duration / 2; ++i)
        relaunched |= transition.Process(loop.data(), loop.size(), 0, loop.size(),
                                         transitionPhase, 1, 1) > 0.01f;
    Require(relaunched, "sparse-to-dense transition does not wait for stale interval");

    config.overlap = 1.0f;
    Voice square;
    Require(square.Initialize(sampleRate, config), "square window initializes");
    float squarePhase = 0.0f;
    for (int i = 0; i <= 48; ++i)
    {
        const float sample = square.Process(loop.data(), loop.size(), 0, loop.size(),
                                            squarePhase, 1, 1);
        if (i == 0)
            Require(std::fabs(sample) < 0.00001f, "square fade starts at zero");
        if (i == 24)
            Require(sample > 0.24f && sample < 0.28f, "square fade reaches half at 0.5 ms");
        if (i == 48)
            Require(sample > 0.49f && sample < 0.53f, "square fade reaches full at 1 ms");
    }

    config.grainDurationMs = 20.0f;
    config.overlap = 1.0f;
    config.windowShape = 7;
    config.grainVolumeSpreadPercent = 100.0f;
    Voice random;
    Require(random.Initialize(sampleRate, config), "drop voice initializes");
    float phase = 0.0f;
    int silent = 0;
    for (int i = 0; i < duration * 200; ++i)
    {
        const float sample = random.Process(loop.data(), loop.size(), 0, loop.size(),
                                            phase, 1, 1);
        if (i % duration == duration / 2 && sample == 0.0f)
            ++silent;
    }
    Require(silent > 70 && silent < 130, "maximum volume spread drops about half of grains");

    config = aurora::dsp::GranularConfig{};
    config.grainDurationMs = 20.0f;
    config.overlap = 1.0f;
    config.windowShape = 7;
    Voice plain, scatter;
    Require(plain.Initialize(sampleRate, config), "plain scatter reference initializes");
    config.positionSpreadMs = 250.0f;
    config.positionSpreadChancePercent = 100.0f;
    Require(scatter.Initialize(sampleRate, config), "scatter voice initializes");
    std::fill(loop.begin(), loop.end(), 0.75f);
    std::fill(loop.begin(), loop.begin() + 242, 0.0f);
    float a = 0, b = 0;
    double scatterEnergy = 0.0;
    for (int i = 0; i < 10000; ++i)
    {
        const float p = plain.Process(loop.data(), loop.size(), 0, 240, a, 1, 1);
        const float s = scatter.Process(loop.data(), loop.size(), 0, 240, b, 1, 1);
        Require(std::fabs(p) < 0.00001f, "unscattered grains remain in selected loop");
        scatterEnergy += std::fabs(s);
    }
    Require(scatterEnergy > 1000.0, "scattered grains read outside the selected loop");

    config.positionSpreadMs = 0.0f;
    config.windowShape = 7;
    config.grainDurationMs = 20.0f;
    std::vector<float> ramp(48000);
    for (std::size_t i = 0; i < ramp.size(); ++i)
        ramp[i] = static_cast<float>(i % 16) / 16.0f;
    Voice linear, nearest;
    config.interpolation = 0;
    Require(linear.Initialize(sampleRate, config), "linear comparison initializes");
    config.interpolation = 2;
    Require(nearest.Initialize(sampleRate, config), "nearest comparison initializes");
    a = b = 0.0f;
    double interpolationDifference = 0.0;
    for (int i = 0; i < 5000; ++i)
    {
        const float x = linear.Process(ramp.data(), ramp.size(), 0, ramp.size(), a, 0, 0.5f);
        const float y = nearest.Process(ramp.data(), ramp.size(), 0, ramp.size(), b, 0, 0.5f);
        interpolationDifference += std::fabs(x - y);
    }
    Require(interpolationDifference > 50.0, "nearest interpolation changes fractional reads");

    for (int shape = 0; shape < 8; ++shape)
    {
        config.interpolation = 0;
        config.windowShape = shape;
        Voice window;
        Require(window.Initialize(sampleRate, config), "creative window initializes");
        float p = 0.0f;
        double mean = 0.0;
        for (int i = 0; i < duration * 4; ++i)
        {
            const float sample = window.Process(loop.data(), loop.size(), 500, loop.size(),
                                                p, 1, 1);
            Require(std::isfinite(sample), "creative window output is finite");
            if (i >= duration * 2)
                mean += sample;
        }
        Require(mean / (duration * 2) > 0.65 && mean / (duration * 2) < 0.85,
                "each creative window retains normalized mean");
    }
}

void TestRandomizedGrainControls()
{
    using Voice = aurora::dsp::GranularVoice;
    aurora::dsp::GranularConfig config;
    Require(config.Parse("{\"settings\":{\"grain-duration-variation-percent\":50,"
                         "\"position-spread-ms\":25,\"overlap\":5,"
                         "\"overlap-jitter-percent\":75}}")
                && Near(config.grainDurationChancePercent, 100.0f)
                && Near(config.positionSpreadChancePercent, 100.0f)
                && Near(config.overlapJitterPercent, 75.0f),
            "legacy nonzero ranges retain always-on probability");
    Require(config.Parse("{\"settings\":{\"grain-duration-variation-percent\":50,"
                         "\"grain-duration-chance-percent\":0,"
                         "\"position-spread-ms\":25,"
                         "\"position-spread-chance-percent\":0}}")
                && config.grainDurationChancePercent == 0.0f
                && config.positionSpreadChancePercent == 0.0f,
            "explicit zero probability overrides legacy defaults");

    constexpr int sampleRate = 48000;
    constexpr int duration = 960;
    constexpr int period = 3840;
    std::vector<float> loop(sampleRate, 0.5f);
    config = aurora::dsp::GranularConfig{};
    config.grainAlignmentMs = 0.0f;
    config.grainDurationMs = 20.0f;
    config.grainDurationVariationPercent = 100.0f;
    config.overlap = 0.25f;
    config.windowShape = 7;
    Voice fixed, variable;
    Require(fixed.Initialize(sampleRate, config), "zero duration chance initializes");
    config.grainDurationChancePercent = 50.0f;
    Require(variable.Initialize(sampleRate, config), "half duration chance initializes");
    float fixedPhase = 0.0f, variedPhase = 0.0f;
    int variedGrains = 0;
    for (int grain = 0; grain < 100; ++grain)
    {
        int fixedSamples = 0, variedSamples = 0;
        for (int i = 0; i < period; ++i)
        {
            fixedSamples += fixed.Process(loop.data(), loop.size(), 0, loop.size(),
                                          fixedPhase, 0, 1) > 0.00001f;
            variedSamples += variable.Process(loop.data(), loop.size(), 0, loop.size(),
                                               variedPhase, 0, 1) > 0.00001f;
        }
        Require(std::abs(fixedSamples - (duration - 1)) <= 2,
                "zero probability keeps base duration");
        variedGrains += std::abs(variedSamples - fixedSamples) > 3;
    }
    Require(variedGrains > 30 && variedGrains < 70,
            "duration chance varies approximately half of grains");

    config.grainDurationVariationPercent = 0.0f;
    config.grainDurationChancePercent = 0.0f;
    config.overlapJitterPercent = 100.0f;
    Voice jitter;
    Require(jitter.Initialize(sampleRate, config), "jitter voice initializes");
    float jitterPhase = 0.0f, previous = 0.0f;
    int lastStart = -1, shortIntervals = 0, longIntervals = 0;
    for (int i = 0; i < period * 100; ++i)
    {
        const float sample = jitter.Process(loop.data(), loop.size(), 0, loop.size(),
                                            jitterPhase, 0, 1);
        if (sample > 0.00001f && previous <= 0.00001f)
        {
            if (lastStart >= 0)
            {
                const int interval = i - lastStart;
                shortIntervals += interval < period * 3 / 4;
                longIntervals += interval > period * 5 / 4;
            }
            lastStart = i;
        }
        previous = sample;
    }
    Require(shortIntervals > 10 && longIntervals > 10,
            "jitter creates both shorter and longer launch intervals");

    config.overlapJitterPercent = 0.0f;
    config.positionSpreadMs = 250.0f;
    config.positionSpreadChancePercent = 50.0f;
    std::fill(loop.begin(), loop.end(), 0.5f);
    std::fill(loop.begin(), loop.begin() + 242, 0.0f);
    Voice scatter;
    Require(scatter.Initialize(sampleRate, config), "probabilistic scatter initializes");
    float phase = 0.0f;
    int scattered = 0;
    for (int grain = 0; grain < 100; ++grain)
    {
        float midpoint = 0.0f;
        for (int i = 0; i < period; ++i)
        {
            const float sample = scatter.Process(loop.data(), loop.size(), 0, 240,
                                                 phase, 0, 1);
            if (i == duration / 2)
                midpoint = sample;
        }
        scattered += midpoint > 0.1f;
    }
    Require(scattered > 30 && scattered < 70,
            "position chance scatters approximately half of grains");

    config.positionSpreadChancePercent = 100.0f;
    Voice latched, unchanged;
    Require(latched.Initialize(sampleRate, config) && unchanged.Initialize(sampleRate, config),
            "scatter latching voices initialize");
    float latchPhase = 0.0f, unchangedPhase = 0.0f;
    for (int i = 0; i < duration; ++i)
    {
        if (i == 100)
            latched.SetPositionOptions(0.0f, 0.0f, 0.0f);
        const float actual = latched.Process(loop.data(), loop.size(), 0, 240,
                                             latchPhase, 0, 1);
        const float expected = unchanged.Process(loop.data(), loop.size(), 0, 240,
                                                 unchangedPhase, 0, 1);
        Require(Near(actual, expected, 0.00001f), "active scatter mode remains latched");
    }

    config.positionSpreadMs = 0.0f;
    config.positionSpreadChancePercent = 0.0f;
    config.grainVolumeSpreadPercent = 50.0f;
    Voice volume;
    Require(volume.Initialize(sampleRate, config), "probabilistic volume initializes");
    phase = 0.0f;
    int full = 0, quiet = 0, dropped = 0;
    for (int grain = 0; grain < 200; ++grain)
    {
        float midpoint = 0.0f;
        for (int i = 0; i < period; ++i)
        {
            const float sample = volume.Process(loop.data(), loop.size(), 0, loop.size(),
                                                phase, 0, 1);
            if (i == duration / 2)
                midpoint = sample;
        }
        if (midpoint == 0.0f)
            ++dropped;
        else if (midpoint < 0.49f)
            ++quiet;
        else
            ++full;
    }
    Require(dropped > 25 && dropped < 75 && quiet > 40 && full > 40,
            "volume probability creates dropped, attenuated, and unmodified grains");

    for (std::size_t i = 0; i < loop.size(); ++i)
        loop[i] = std::sin(6.28318530718f * 997.0f * i / sampleRate);
    config.grainVolumeSpreadPercent = 0.0f;
    config.pitchSpreadSemitones = 6.0f;
    config.pitchSpreadChancePercent = 50.0f;
    Voice pitch, pitchReference;
    Require(pitch.Initialize(sampleRate, config), "probabilistic pitch initializes");
    config.pitchSpreadSemitones = 0.0f;
    Require(pitchReference.Initialize(sampleRate, config), "pitch reference initializes");
    float pitchPhase = 0.0f, referencePhase = 0.0f;
    int pitched = 0;
    for (int grain = 0; grain < 100; ++grain)
    {
        float actual = 0.0f, expected = 0.0f;
        for (int i = 0; i <= duration / 2; ++i)
        {
            actual = pitch.Process(loop.data(), loop.size(), 0, loop.size(), pitchPhase, 0, 1);
            expected = pitchReference.Process(loop.data(), loop.size(), 0, loop.size(),
                                              referencePhase, 0, 1);
        }
        pitched += std::fabs(actual - expected) > 0.001f;
        for (int i = duration / 2 + 1; i < period; ++i)
        {
            pitch.Process(loop.data(), loop.size(), 0, loop.size(), pitchPhase, 0, 1);
            pitchReference.Process(loop.data(), loop.size(), 0, loop.size(),
                                   referencePhase, 0, 1);
        }
    }
    Require(pitched > 30 && pitched < 70,
            "pitch chance controls probability independently of range");

    std::fill(loop.begin(), loop.end(), 0.5f);
    config.pitchSpreadSemitones = 0.0f;
    config.overlap = 5.0f;
    Voice dense;
    Require(dense.Initialize(sampleRate, config), "five-grain overlap initializes");
    phase = 0.0f;
    double mean = 0.0;
    for (int i = 0; i < duration * 10; ++i)
    {
        const float sample = dense.Process(loop.data(), loop.size(), 0, loop.size(),
                                           phase, 1, 1);
        if (i >= duration * 5)
            mean += sample;
    }
    Require(std::fabs(mean / (duration * 5) - 0.5) < 0.02,
            "five-grain overlap preserves constant-signal mean");

    config.grainDurationMs = 2.0f;
    config.grainDurationVariationPercent = 100.0f;
    config.grainDurationChancePercent = 100.0f;
    config.overlapJitterPercent = 100.0f;
    config.grainAlignmentMs = 2.0f;
    config.minFrequencyHz = 40.0f;
    config.maxFrequencyHz = 15000.0f;
    Voice extreme;
    Require(extreme.Initialize(sampleRate, config), "extreme grain settings initialize");
    phase = 0.0f;
    for (int i = 0; i < 24000; ++i)
    {
        const float sample = extreme.Process(loop.data(), loop.size(), 0, loop.size(),
                                             phase, 4, 8);
        Require(std::isfinite(sample) && std::fabs(sample) < 10.0f,
                "extreme jitter and overlap produce bounded finite samples");
    }
}

void TestFrequencyOptionsControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    Require(Controls::MapGrainFrequency(0.0f, true) == 0.0f
                && Controls::MapGrainFrequency(1.0f, false) == 0.0f
                && Near(Controls::MapGrainFrequency(0.0f, false), 20.0f)
                && Near(Controls::MapGrainFrequency(1.0f, true), 20000.0f, 0.01f)
                && Near(Controls::MapGrainFrequency(0.01f, true), 20.0f)
                && Near(Controls::MapGrainFrequency(0.99f, false), 20000.0f, 0.01f)
                && Near(Controls::MapGrainFrequency(0.5f, true), 632.4555f, 0.01f),
            "frequency controls cover logarithmic range and off endpoints");
    for (float frequency : {40.0f, 1000.0f, 15000.0f})
        Require(Near(Controls::MapGrainFrequency(
                         Controls::GrainFrequencyPickup(frequency, true), false),
                     frequency, 0.05f),
                "frequency pickup inverts logarithmic mapping");

    aurora::dsp::GranularConfig config;
    config.minFrequencyHz = 40.0f;
    config.maxFrequencyHz = 15000.0f;
    Controls controls;
    controls.SetGranularDefaults(config);
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.1f, 0.5f};
    controls.Initialize(inputs);
    for (int i = 0; i < 4; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    inputs[Controls::Atmosphere] = 0.5f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).maxFrequencyHz, 632.4555f, 0.01f),
            "maximum frequency jumps on movement");
    inputs[Controls::Atmosphere] = 1.0f;
    controls.Update(inputs, false);
    Require(controls.GetChannel(0).maxFrequencyHz == 0.0f
                && Near(controls.GetChannel(1).maxFrequencyHz, 15000.0f),
            "maximum can be bypassed on left only");
    inputs[Controls::Atmosphere] = 0.5f;
    controls.Update(inputs, false);
    const float max = controls.GetChannel(0).maxFrequencyHz;
    Require(Near(max, 632.4555f, 0.01f)
                && Near(controls.GetChannel(0).controls[Controls::Atmosphere], 0.1f),
            "maximum frequency changes without moving normal loop level");
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).minFrequencyHz, 40.0f),
            "Shift alone preserves minimum");
    inputs[Controls::Atmosphere] = 0.0f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).minFrequencyHz == 0.0f
                && Near(controls.GetChannel(1).minFrequencyHz, 40.0f)
                && controls.ShiftActionTriggeredThisUpdate(),
            "minimum pickup bypasses only left and consumes Shift");
    inputs[Controls::Atmosphere] = 1.0f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).minFrequencyHz < max
                && controls.GetChannel(0).minFrequencyHz > max * 0.999f
                && controls.GetChannel(0).maxFrequencyHz == max,
            "minimum clamps below maximum without moving it");
    inputs[Controls::Atmosphere] = 0.4f;
    controls.Update(inputs, true);
    const float min = controls.GetChannel(0).minFrequencyHz;
    controls.Update(inputs, false);
    Require(controls.GetChannel(0).maxFrequencyHz == max,
            "Shift release does not jump maximum");
    inputs[Controls::Atmosphere] = 0.6f;
    controls.Update(inputs, false);
    inputs[Controls::Atmosphere] = 0.0f;
    controls.Update(inputs, false);
    Require(controls.GetChannel(0).maxFrequencyHz > min
                && controls.GetChannel(0).maxFrequencyHz < min * 1.001f
                && controls.GetChannel(0).minFrequencyHz == min,
            "maximum clamps above minimum without moving it");
    controls.CycleMode(inputs);
    inputs[Controls::Atmosphere] = 1.0f;
    controls.Update(inputs, false);
    Require(controls.GetChannel(1).maxFrequencyHz == 0.0f
                && controls.GetChannel(0).maxFrequencyHz > min,
            "right maximum can be edited independently");

    Controls edge;
    config.minFrequencyHz = 20.0f;
    config.maxFrequencyHz = 20000.0f;
    edge.SetGranularDefaults(config);
    edge.SetGranularControlsEnabled(true);
    float values[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f};
    edge.Initialize(values);
    for (int i = 0; i < 4; ++i)
        edge.CycleMode(values);
    values[Controls::Atmosphere] = 0.99f;
    edge.Update(values, false);
    Require(Near(edge.GetChannel(0).maxFrequencyHz, 20000.0f, 0.01f),
            "maximum frequency endpoint is distinct from bypass");
    edge.Update(values, true);
    values[Controls::Atmosphere] = 0.01f;
    edge.Update(values, true);
    values[Controls::Atmosphere] = 0.0f;
    edge.Update(values, true);
    values[Controls::Atmosphere] = 0.01f;
    edge.Update(values, true);
    Require(Near(edge.GetChannel(0).minFrequencyHz, 20.0f, 0.01f),
            "minimum frequency endpoint is distinct from bypass");

    Controls bypass;
    aurora::dsp::GranularConfig defaults;
    bypass.SetGranularDefaults(defaults);
    bypass.SetGranularControlsEnabled(true);
    values[Controls::Atmosphere] = 0.99f;
    bypass.Initialize(values);
    for (int i = 0; i < 4; ++i)
        bypass.CycleMode(values);
    bypass.Update(values, false);
    Require(bypass.GetChannel(0).maxFrequencyHz == 0.0f,
            "bypassed maximum does not engage at nearby enabled endpoint");
    values[Controls::Atmosphere] = 0.95f;
    bypass.Update(values, false);
    values[Controls::Atmosphere] = 0.99f;
    bypass.Update(values, false);
    Require(Near(bypass.GetChannel(0).maxFrequencyHz, 20000.0f, 0.01f),
            "maximum engages after bypass pickup");
}

void TestLiveFrequencyChanges()
{
    using Voice = aurora::dsp::GranularVoice;
    constexpr float pi = 3.14159265358979323846f;
    std::vector<float> loop(48000);
    for (std::size_t i = 0; i < loop.size(); ++i)
        loop[i] = std::sin(2.0f * pi * 8000.0f * i / 48000.0f);
    aurora::dsp::GranularConfig config;
    config.grainAlignmentMs = 0.0f;
    config.grainDurationMs = 500.0f;
    config.overlap = 1.0f;
    Voice changed, baseline;
    Require(changed.Initialize(48000, config) && baseline.Initialize(48000, config),
            "live filter test voices initialize");
    float a = 0.0f, b = 0.0f;
    changed.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1);
    baseline.Process(loop.data(), loop.size(), 0, loop.size(), b, 0, 1);
    changed.SetFrequencyRange(200.0f, 1000.0f);
    for (int i = 1; i < 24000; ++i)
    {
        const float actual = changed.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1);
        const float expected = baseline.Process(loop.data(), loop.size(), 0, loop.size(), b, 0, 1);
        Require(Near(actual, expected, 0.00001f),
                "frequency change does not alter active grain");
    }
    config.minFrequencyHz = 200.0f;
    config.maxFrequencyHz = 1000.0f;
    Voice target;
    Require(target.Initialize(48000, config), "filter target initializes");
    float c = 0.0f;
    double filtered = 0.0, unfiltered = 0.0;
    for (int i = 0; i < 20000; ++i)
    {
        const float actual = changed.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1);
        const float expected = target.Process(loop.data(), loop.size(), 0, loop.size(), c, 0, 1);
        const float plain = baseline.Process(loop.data(), loop.size(), 0, loop.size(), b, 0, 1);
        Require(Near(actual, expected, 0.00001f),
                "new grain uses same filters as configured voice");
        filtered += actual * actual;
        unfiltered += plain * plain;
    }
    Require(filtered < unfiltered * 0.02, "live low-pass attenuates high tone");
    changed.SetFrequencyRange(0.0f, 0.0f);
    for (int i = 20000; i < 24000; ++i)
    {
        changed.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1);
        baseline.Process(loop.data(), loop.size(), 0, loop.size(), b, 0, 1);
    }
    for (int i = 0; i < 5000; ++i)
    {
        const float actual = changed.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1);
        const float expected = baseline.Process(loop.data(), loop.size(), 0, loop.size(), b, 0, 1);
        Require(Near(actual, expected, 0.00001f),
                "bypass takes effect on new grain without stale coefficients");
    }
}

void TestFrequencyStereoRouting()
{
    using Looper = aurora::dsp::StereoLooper;
    constexpr std::size_t frames = 12000;
    constexpr float pi = 3.14159265358979323846f;
    std::vector<float> left(frames), right(frames), input(frames, 0.0f);
    std::vector<float> outLeft(frames), outRight(frames);
    Looper looper;
    Require(looper.Initialize(left.data(), right.data(), frames, frames)
                && looper.InitializeGranular(48000),
            "stereo frequency looper initializes");
    for (std::size_t i = 0; i < frames; ++i)
        left[i] = right[i] = std::sin(2.0f * pi * 8000.0f * i / 48000.0f);
    looper.SetGranularEnabled(true);
    looper.SetGranularFrequencyRange(0, 0.0f, 1000.0f);
    Looper::ChannelParameters lp;
    lp.inputMonitorLevel = 0.0f;
    auto rp = lp;
    rp.pan = 1.0f;
    looper.ProcessBlock(input.data(), input.data(), outLeft.data(), outRight.data(),
                        frames, lp, rp);
    double leftEnergy = 0.0, rightEnergy = 0.0;
    for (std::size_t i = 6000; i < frames; ++i)
    {
        leftEnergy += outLeft[i] * outLeft[i];
        rightEnergy += outRight[i] * outRight[i];
    }
    Require(leftEnergy < rightEnergy * 0.02,
            "left filter setter attenuates only left playback");
}

void TestCubicInterpolationAccuracy()
{
    constexpr std::size_t sampleRate = 48000;
    constexpr float pi = 3.14159265358979323846f;
    constexpr float ratio = 0.5f;
    std::vector<float> loop(4096);
    for (std::size_t i = 0; i < loop.size(); ++i)
        loop[i] = std::sin(2.0f * pi * 9000.0f * i / sampleRate);
    double error[2]{};
    for (int interpolation = 0; interpolation < 2; ++interpolation)
    {
        aurora::dsp::GranularConfig config;
        config.interpolation = interpolation;
        aurora::dsp::GranularVoice voice;
        Require(voice.Initialize(sampleRate, config), "quality voice initializes");
        float phase = 0.0f;
        for (std::size_t i = 0; i < 12000; ++i)
        {
            const float output = voice.Process(loop.data(), loop.size(), 0.0f,
                                               static_cast<float>(loop.size()),
                                               phase, ratio, ratio);
            if (i >= 4000)
            {
                const double expected = std::sin(2.0 * pi * 9000.0
                                                 * ratio * i / sampleRate);
                const double delta = output - expected;
                error[interpolation] += delta * delta;
            }
        }
    }
    Require(error[1] < error[0] * 0.6,
            "cubic interpolation reduces high-frequency reconstruction error");
}

void TestConfiguredWindowAndOverlap()
{
    std::vector<float> loop(48000, 0.5f);
    for (int shape = 0; shape < 3; ++shape)
    {
        aurora::dsp::GranularConfig config;
        config.windowShape = shape;
        config.grainDurationMs = 120.0f;
        config.overlap = 3.0f;
        aurora::dsp::GranularVoice voice;
        Require(voice.Initialize(48000, config), "configured window initializes");
        float phase = 0.0f;
        double mean = 0.0;
        for (std::size_t i = 0; i < 16000; ++i)
        {
            const float output = voice.Process(loop.data(), loop.size(), 0.0f,
                                               static_cast<float>(loop.size()),
                                               phase, 4.0f, 1.0f);
            if (i >= 8000)
                mean += output;
        }
        Require(std::fabs(mean / 8000.0 - 0.5) < 0.02,
                "window and overlap normalization preserves constant signal level");
    }
}

void TestGranularControlRanges()
{
    using Controls = aurora::dsp::KarmaControlState;
    Require(Near(Controls::MapGranularSpeed(0.0f), -4.0f)
                && Near(Controls::MapGranularSpeed(0.5f), 0.0f)
                && Near(Controls::MapGranularSpeed(0.805f), 1.0f)
                && Near(Controls::MapGranularSpeed(0.83f), 1.0f)
                && Near(Controls::MapGranularSpeed(0.855f), 1.0f)
                && Near(Controls::MapGranularSpeed(1.0f), 4.0f),
            "granular speed has unity detent and retains 4x endpoints");
    Require(Near(Controls::MapGranularLevel(0.0f), 0.0f)
                && Near(Controls::MapGranularLevel(0.5f), 1.0f)
                && Near(Controls::MapGranularLevel(1.0f), 2.0f),
            "granular level controls provide up to 2x gain");
    Require(Near(Controls::MapGranularPitchRatio(0.5f), 1.0f)
                && Near(Controls::MapGranularPitchRatio(0.485f), 1.0f)
                && Near(Controls::MapGranularPitchRatio(0.515f), 1.0f)
                && Near(Controls::MapGranularPitchRatio(0.0f), 0.125f)
                && Near(Controls::MapGranularPitchRatio(1.0f), 8.0f),
            "Reflect spans three octaves in either direction from unity");
}

void TestGranularOptionsScreens()
{
    using Controls = aurora::dsp::KarmaControlState;
    float inputs[Controls::ControlCount] = {0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f};
    Controls controls;
    controls.Initialize(inputs);
    controls.SetGranularControlsEnabled(true);
    controls.CycleMode(inputs);
    Require(controls.GetMode() == Controls::Mode::Left, "LR cycles to L");
    controls.CycleMode(inputs);
    Require(controls.GetMode() == Controls::Mode::Right, "L cycles to R");
    controls.CycleMode(inputs);
    Require(controls.GetMode() == Controls::Mode::BothOptions
                && controls.IsOptionsScreen()
                && !controls.IsChannelActive(0) && !controls.IsChannelActive(1),
            "R cycles to LR options without selecting recording channels");
    const auto left = controls.GetChannel(0);
    const auto right = controls.GetChannel(1);
    controls.Update(inputs, true);
    for (float& input : inputs)
        input = 0.9f;
    controls.Update(inputs, true);
    Require(controls.ShiftActionTriggeredThisUpdate(),
            "shifted movement does not also navigate screens");
    controls.Update(inputs, false);
    for (std::size_t i = 0; i < Controls::ControlCount; ++i)
        Require(Near(controls.GetChannel(0).controls[i], left.controls[i])
                    && Near(controls.GetChannel(1).controls[i], right.controls[i]),
                "options controls leave playback parameters unchanged");
    Require(controls.GetBlurSpeedMode() == Controls::BlurSpeedMode::Continuous
                && controls.GetWindowUpdateMode() == Controls::WindowUpdateMode::Smooth,
            "shifted options controls do not toggle playback modes");
    controls.CycleMode(inputs);
    Require(controls.GetMode() == Controls::Mode::LeftOptions,
            "LR options cycles to L options");
    controls.CycleMode(inputs);
    Require(controls.GetMode() == Controls::Mode::RightOptions,
            "L options cycles to R options");
    controls.CycleMode(inputs);
    Require(controls.GetMode() == Controls::Mode::Both, "R options cycles to LR");
    controls.Update(inputs, false);
    for (std::size_t i = 0; i < Controls::ControlCount; ++i)
        Require(Near(controls.GetChannel(0).controls[i], left.controls[i])
                    && Near(controls.GetChannel(1).controls[i], right.controls[i]),
                "returning to LR preserves both playback parameter sets");
    inputs[Controls::Warp] = 0.95f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).controls[Controls::Warp], 0.95f)
                && Near(controls.GetChannel(1).controls[Controls::Warp], 0.95f),
            "LR controls jump together on movement");

    Controls direct;
    direct.Initialize(inputs);
    direct.CycleMode(inputs);
    direct.CycleMode(inputs);
    direct.CycleMode(inputs);
    Require(direct.GetMode() == Controls::Mode::Both,
            "non-granular firmware retains its original three-screen cycle");
}

void TestBothOptionsControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    for (int shifted = 0; shifted < 2; ++shifted)
        for (std::size_t control = 0; control < Controls::ControlCount; ++control)
        {
            Controls state;
            state.SetGranularControlsEnabled(true);
            float inputs[Controls::ControlCount] = {0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f};
            state.Initialize(inputs);
            for (int i = 0; i < 4; ++i)
                state.CycleMode(inputs);
            inputs[control] = 0.3f;
            state.Update(inputs, false);
            state.CycleMode(inputs);
            inputs[control] = 0.6f;
            state.Update(inputs, false);
            state.CycleMode(inputs);
            state.CycleMode(inputs);
            state.CycleMode(inputs);
            state.CycleMode(inputs);
            Require(state.GetMode() == Controls::Mode::BothOptions,
                    "combined options page is reached after R");
            const auto left = state.GetChannel(0);
            const auto right = state.GetChannel(1);
            state.Update(inputs, shifted != 0);
            Require(Near(state.GetChannel(0).grainDurationMs, left.grainDurationMs)
                        && Near(state.GetChannel(1).grainDurationMs, right.grainDurationMs)
                        && Near(state.GetChannel(0).positionSpreadChancePercent,
                                left.positionSpreadChancePercent)
                        && Near(state.GetChannel(1).positionSpreadChancePercent,
                                right.positionSpreadChancePercent)
                        && Near(state.GetChannel(0).grainOverlap, left.grainOverlap)
                        && Near(state.GetChannel(1).grainOverlap, right.grainOverlap)
                        && Near(state.GetChannel(0).pitchSpreadSemitones, left.pitchSpreadSemitones)
                        && Near(state.GetChannel(1).pitchSpreadSemitones, right.pitchSpreadSemitones)
                        && Near(state.GetChannel(0).grainVolumeSpreadPercent,
                                left.grainVolumeSpreadPercent)
                        && Near(state.GetChannel(1).grainVolumeSpreadPercent,
                                right.grainVolumeSpreadPercent)
                        && Near(state.GetChannel(0).maxFrequencyHz, left.maxFrequencyHz)
                        && Near(state.GetChannel(1).maxFrequencyHz, right.maxFrequencyHz),
                    "entering combined options preserves individual settings");
            inputs[control] = 0.9f;
            state.Update(inputs, shifted != 0);
            const auto& l = state.GetChannel(0);
            const auto& r = state.GetChannel(1);
            switch (control)
            {
                case Controls::Warp:
                    Require(shifted
                                ? Near(l.grainDurationVariationPercent, 90.0f)
                                      && Near(r.grainDurationVariationPercent, 90.0f)
                                      && Near(l.grainDurationChancePercent, 90.0f)
                                      && Near(r.grainDurationChancePercent, 90.0f)
                                : Near(l.grainDurationMs, Controls::MapGrainDuration(0.9f))
                                      && Near(r.grainDurationMs, Controls::MapGrainDuration(0.9f)),
                            "combined Warp updates both option channels");
                    break;
                case Controls::Time:
                    Require(shifted ? Near(l.pitchSpreadSemitones, 32.0f)
                                          && Near(r.pitchSpreadSemitones, 32.0f)
                                    : Near(l.pitchSpreadChancePercent, 90.0f)
                                          && Near(r.pitchSpreadChancePercent, 90.0f),
                            "combined Time updates both option channels");
                    break;
                case Controls::Blur:
                    Require(shifted ? l.positionSpreadUsesLoopFraction
                                          && r.positionSpreadUsesLoopFraction
                                          && Near(l.positionSpreadLoopFraction, 0.729f)
                                          && Near(r.positionSpreadLoopFraction, 0.729f)
                                    : Near(l.positionSpreadChancePercent, 90.0f)
                                          && Near(r.positionSpreadChancePercent, 90.0f)
                                          && !l.grainAlignmentEnabled && !r.grainAlignmentEnabled,
                            "combined Blur updates both option channels");
                    break;
                case Controls::Reflect:
                    Require(shifted ? l.grainWindowShape == 7 && r.grainWindowShape == 7
                                    : Near(l.grainVolumeSpreadPercent, 90.0f)
                                          && Near(r.grainVolumeSpreadPercent, 90.0f),
                            "combined Reflect updates both option channels");
                    break;
                case Controls::Atmosphere:
                    Require(shifted
                                ? l.minFrequencyHz < l.maxFrequencyHz
                                      && r.minFrequencyHz < r.maxFrequencyHz
                                      && l.minFrequencyHz > 0.0f && r.minFrequencyHz > 0.0f
                                      && l.minFrequencyHz != r.minFrequencyHz
                                      && l.maxFrequencyHz == left.maxFrequencyHz
                                      && r.maxFrequencyHz == right.maxFrequencyHz
                                : Near(l.maxFrequencyHz, Controls::MapGrainFrequency(0.9f, false))
                                      && Near(r.maxFrequencyHz, Controls::MapGrainFrequency(0.9f, false)),
                            "combined Atmosphere updates both with per-channel cutoff limits");
                    break;
                case Controls::Mix:
                    Require(shifted ? Near(l.grainOverlapJitterPercent, 90.0f)
                                          && Near(r.grainOverlapJitterPercent, 90.0f)
                                    : Near(l.grainOverlap, Controls::MapGrainOverlap(0.9f))
                                          && Near(r.grainOverlap, Controls::MapGrainOverlap(0.9f)),
                            "combined Mix updates both option channels");
                    break;
                default:
                    Require(false, "unknown control");
            }
            if (shifted)
                Require(state.ShiftActionTriggeredThisUpdate(),
                        "combined shifted option movement consumes Shift");
        }

    Controls state;
    state.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    float knobs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    float cv[Controls::ControlCount]{};
    state.Initialize(inputs);
    state.Update(inputs, false, 0.5f, 0.5f, knobs, cv);
    for (int i = 0; i < 3; ++i)
        state.CycleMode(inputs);
    inputs[Controls::Warp] = 0.8f;
    state.Update(inputs, false, 0.5f, 0.5f, knobs, cv);
    Require(Near(state.GetChannel(0).grainDurationMs, 60.0f)
                && Near(state.GetChannel(1).grainDurationMs, 60.0f),
            "combined options ignores filter settling without source movement");
    cv[Controls::Warp] = 0.03f;
    state.Update(inputs, false, 0.5f, 0.5f, knobs, cv);
    Require(Near(state.GetChannel(0).grainDurationMs, Controls::MapGrainDuration(0.8f))
                && Near(state.GetChannel(1).grainDurationMs, Controls::MapGrainDuration(0.8f)),
            "CV movement activates both combined option channels");

    Controls hysteresis;
    hysteresis.SetGranularControlsEnabled(true);
    float values[Controls::ControlCount] = {0.5f, 0.5f, 0.2f, 0.2f, 0.5f, 0.5f};
    hysteresis.Initialize(values);
    for (int i = 0; i < 4; ++i)
        hysteresis.CycleMode(values);
    values[Controls::Blur] = 0.8f;
    hysteresis.Update(values, false);
    hysteresis.Update(values, true);
    values[Controls::Reflect] = 0.8f;
    hysteresis.Update(values, true);
    hysteresis.Update(values, false);
    hysteresis.CycleMode(values);
    values[Controls::Blur] = 0.2f;
    hysteresis.Update(values, false);
    hysteresis.Update(values, true);
    values[Controls::Reflect] = 0.2f;
    hysteresis.Update(values, true);
    hysteresis.Update(values, false);
    for (int i = 0; i < 4; ++i)
        hysteresis.CycleMode(values);
    Require(!hysteresis.GetChannel(0).grainAlignmentEnabled
                && hysteresis.GetChannel(1).grainAlignmentEnabled
                && hysteresis.GetChannel(0).grainWindowShape !=
                       hysteresis.GetChannel(1).grainWindowShape,
            "individual pages can set different hysteresis states");
    values[Controls::Blur] = 0.5f;
    hysteresis.Update(values, false);
    Require(!hysteresis.GetChannel(0).grainAlignmentEnabled
                && !hysteresis.GetChannel(1).grainAlignmentEnabled,
            "combined alignment hysteresis follows the left channel");
    hysteresis.Update(values, true);
    values[Controls::Reflect] = 0.5f;
    hysteresis.Update(values, true);
    Require(hysteresis.GetChannel(0).grainWindowShape == 4
                && hysteresis.GetChannel(1).grainWindowShape == 4,
            "combined window hysteresis follows the left channel");
}

void TestOptionsReturnSpeedPitchPickup()
{
    using Controls = aurora::dsp::KarmaControlState;
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.3f, 0.2f, 0.5f, 0.5f};
    Controls controls;
    controls.SetGranularControlsEnabled(true);
    controls.Initialize(inputs);
    controls.CycleMode(inputs);
    controls.Update(inputs, false);
    controls.CycleMode(inputs);
    inputs[Controls::Blur] = 0.7f;
    inputs[Controls::Reflect] = 0.8f;
    controls.Update(inputs, false);
    controls.CycleMode(inputs);
    inputs[Controls::Blur] = 0.05f;
    inputs[Controls::Reflect] = 0.05f;
    controls.Update(inputs, false);
    controls.CycleMode(inputs);
    controls.CycleMode(inputs);
    controls.CycleMode(inputs);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).controls[Controls::Blur], 0.3f)
                && Near(controls.GetChannel(1).controls[Controls::Blur], 0.7f)
                && Near(controls.GetChannel(0).controls[Controls::Reflect], 0.2f)
                && Near(controls.GetChannel(1).controls[Controls::Reflect], 0.8f),
            "returning from options preserves independent speed and pitch");
    inputs[Controls::Blur] = 0.4f;
    inputs[Controls::Reflect] = 0.4f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).controls[Controls::Blur], 0.4f)
                && Near(controls.GetChannel(1).controls[Controls::Blur], 0.4f)
                && Near(controls.GetChannel(0).controls[Controls::Reflect], 0.4f)
                && Near(controls.GetChannel(1).controls[Controls::Reflect], 0.4f),
            "LR movement applies to both channels immediately");
    inputs[Controls::Blur] = 0.85f;
    inputs[Controls::Reflect] = 0.85f;
    controls.Update(inputs, false);
    for (std::size_t channel = 0; channel < 2; ++channel)
        Require(Near(controls.GetChannel(channel).controls[Controls::Blur], 0.85f)
                    && Near(controls.GetChannel(channel).controls[Controls::Reflect], 0.85f),
                "both channels follow absolute combined values after pickup");
    inputs[Controls::Blur] = 0.83f;
    inputs[Controls::Reflect] = 0.5f;
    controls.Update(inputs, false);
    for (std::size_t channel = 0; channel < 2; ++channel)
        Require(Near(Controls::MapGranularSpeed(
                         controls.GetChannel(channel).controls[Controls::Blur]), 1.0f)
                    && Near(Controls::MapGranularPitchRatio(
                         controls.GetChannel(channel).controls[Controls::Reflect]), 1.0f),
                "physical unity positions reach exact unity for both channels");
    inputs[Controls::Blur] = 0.0f;
    inputs[Controls::Reflect] = 0.0f;
    controls.Update(inputs, false);
    for (std::size_t channel = 0; channel < 2; ++channel)
        Require(Near(Controls::MapGranularSpeed(
                         controls.GetChannel(channel).controls[Controls::Blur]), -4.0f)
                    && Near(Controls::MapGranularPitchRatio(
                         controls.GetChannel(channel).controls[Controls::Reflect]), 0.125f),
                "absolute controls reach minimum endpoints after pickup");
    inputs[Controls::Blur] = 1.0f;
    inputs[Controls::Reflect] = 1.0f;
    controls.Update(inputs, false);
    for (std::size_t channel = 0; channel < 2; ++channel)
        Require(Near(Controls::MapGranularSpeed(
                         controls.GetChannel(channel).controls[Controls::Blur]), 4.0f)
                    && Near(Controls::MapGranularPitchRatio(
                         controls.GetChannel(channel).controls[Controls::Reflect]), 8.0f),
                "absolute controls reach maximum endpoints after pickup");

    controls.CycleMode(inputs);
    controls.CycleMode(inputs);
    controls.CycleMode(inputs);
    inputs[Controls::Blur] = 0.0f;
    inputs[Controls::Reflect] = 0.0f;
    controls.Update(inputs, false);
    controls.CycleMode(inputs);
    controls.CycleMode(inputs);
    controls.CycleMode(inputs);
    controls.Update(inputs, true);
    inputs[Controls::Blur] = 1.0f;
    inputs[Controls::Reflect] = 1.0f;
    controls.Update(inputs, true);
    inputs[Controls::Blur] = 0.0f;
    inputs[Controls::Reflect] = 0.0f;
    controls.Update(inputs, true);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).controls[Controls::Blur], 1.0f)
                && Near(controls.GetChannel(0).controls[Controls::Reflect], 1.0f),
            "shifted movement does not acquire playback pickup on release");
    inputs[Controls::Blur] = 1.0f;
    inputs[Controls::Reflect] = 1.0f;
    controls.Update(inputs, false);
    inputs[Controls::Blur] = 0.83f;
    inputs[Controls::Reflect] = 0.5f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).controls[Controls::Blur], 0.83f)
                && Near(controls.GetChannel(0).controls[Controls::Reflect], 0.5f),
            "pickup rearms on the next options return");

    Controls downward;
    float values[Controls::ControlCount] = {0.5f, 0.5f, 0.83f, 0.5f, 0.5f, 0.5f};
    downward.SetGranularControlsEnabled(true);
    downward.Initialize(values);
    for (int i = 0; i < 4; ++i)
        downward.CycleMode(values);
    values[Controls::Blur] = 1.0f;
    values[Controls::Reflect] = 1.0f;
    downward.Update(values, false);
    downward.CycleMode(values);
    downward.CycleMode(values);
    downward.Update(values, false);
    Require(Near(downward.GetChannel(0).controls[Controls::Blur], 0.83f)
                && Near(downward.GetChannel(0).controls[Controls::Reflect], 0.5f),
            "return from above preserves unity before pickup");
    values[Controls::Blur] = 0.7f;
    values[Controls::Reflect] = 0.4f;
    downward.Update(values, false);
    Require(Near(downward.GetChannel(0).controls[Controls::Blur], 0.7f)
                && Near(downward.GetChannel(1).controls[Controls::Reflect], 0.4f),
            "crossing pickup in the downward direction is recognized");

    Controls direct;
    float directValues[Controls::ControlCount] = {0.5f, 0.5f, 0.3f, 0.2f, 0.5f, 0.5f};
    direct.Initialize(directValues);
    direct.CycleMode(directValues);
    direct.CycleMode(directValues);
    directValues[Controls::Blur] = 0.7f;
    directValues[Controls::Reflect] = 0.8f;
    direct.Update(directValues, false);
    direct.CycleMode(directValues);
    directValues[Controls::Blur] = 0.6f;
    directValues[Controls::Reflect] = 0.7f;
    direct.Update(directValues, false);
    Require(Near(direct.GetChannel(0).controls[Controls::Blur], 0.2f)
                && Near(direct.GetChannel(1).controls[Controls::Blur], 0.6f)
                && Near(direct.GetChannel(0).controls[Controls::Reflect], 0.1f)
                && Near(direct.GetChannel(1).controls[Controls::Reflect], 0.7f),
            "direct build retains relative LR speed and reflect behavior");
}

void TestEveryPlaybackControlPagePickup()
{
    using Controls = aurora::dsp::KarmaControlState;
    for (std::size_t control = 0; control < Controls::ControlCount; ++control)
    {
        float inputs[Controls::ControlCount] = {0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f};
        Controls controls;
        controls.SetGranularControlsEnabled(true);
        controls.Initialize(inputs);
        controls.CycleMode(inputs);
        inputs[control] = 0.3f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[control], 0.3f)
                    && Near(controls.GetChannel(1).controls[control], 0.2f),
                "L page edits only the left playback setting");
        controls.CycleMode(inputs);
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(1).controls[control], 0.2f),
                "R page entry preserves its saved setting");
        inputs[control] = 0.4f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(1).controls[control], 0.4f),
                "R setting jumps on movement");
        inputs[control] = 0.1f;
        controls.Update(inputs, false);
        inputs[control] = 0.7f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[control], 0.3f)
                    && Near(controls.GetChannel(1).controls[control], 0.7f),
                "R control follows the combined input after pickup");
        controls.CycleMode(inputs);
        inputs[control] = 0.9f;
        controls.Update(inputs, false);
        controls.CycleMode(inputs);
        controls.Update(inputs, false);
        controls.CycleMode(inputs);
        controls.Update(inputs, false);
        controls.CycleMode(inputs);
        controls.Update(inputs, false);
        inputs[control] = 0.8f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[control], 0.8f)
                    && Near(controls.GetChannel(1).controls[control], 0.8f),
                "LR movement jumps both channels");
        inputs[control] = 0.65f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[control], 0.65f)
                    && Near(controls.GetChannel(1).controls[control], 0.65f),
                "LR follows both channels");
        inputs[control] = 0.2f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[control], 0.2f)
                    && Near(controls.GetChannel(1).controls[control], 0.2f),
                "LR picks up both channels independently");
        controls.Update(inputs, true);
        inputs[control] = 0.8f;
        controls.Update(inputs, true);
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[control], 0.2f)
                    && Near(controls.GetChannel(1).controls[control], 0.2f),
                "releasing Shift after movement does not jump primary values");
        inputs[control] = 0.1f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[control], 0.1f)
                    && Near(controls.GetChannel(1).controls[control], 0.1f),
                "primary control resumes after pickup following Shift");
    }
}

void TestPickupNearSavedValues()
{
    using Controls = aurora::dsp::KarmaControlState;
    float inputs[Controls::ControlCount] = {0.5f, 0.997f, 0.5f, 0.5f, 0.5f, 0.5f};
    Controls controls;
    controls.SetGranularControlsEnabled(true);
    controls.Initialize(inputs);
    controls.CycleMode(inputs);
    inputs[Controls::Time] = 0.5f;
    controls.Update(inputs, false);
    controls.CycleMode(inputs);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).controls[Controls::Time], 0.997f),
            "right length stays saved before pickup");
    inputs[Controls::Time] = 0.989f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).controls[Controls::Time], 0.989f),
            "approaching within one percent picks up near an unreachable endpoint");
    inputs[Controls::Time] = 0.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).controls[Controls::Time], 0.0f),
            "picked up length reaches minimum");

    Controls nearby;
    float values[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    nearby.SetGranularControlsEnabled(true);
    nearby.Initialize(values);
    values[Controls::Time] = 0.505f;
    nearby.CycleMode(values);
    nearby.Update(values, false);
    Require(Near(nearby.GetChannel(0).controls[Controls::Time], 0.5f),
            "page entry near a saved value does not jump");
    values[Controls::Time] = 0.506f;
    nearby.Update(values, false);
    Require(Near(nearby.GetChannel(0).controls[Controls::Time], 0.5f),
            "moving away from a nearby saved value does not pick it up");
    values[Controls::Time] = 0.53f;
    nearby.Update(values, false);
    Require(Near(nearby.GetChannel(0).controls[Controls::Time], 0.53f),
            "deliberate movement activates control");
}

void TestRawMovementActivation()
{
    using Controls = aurora::dsp::KarmaControlState;
    Controls controls;
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    float knobs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    float cv[Controls::ControlCount]{};
    controls.Initialize(inputs);
    controls.Update(inputs, false, 0.5f, 0.5f, knobs, cv);
    controls.CycleMode(inputs);
    inputs[Controls::Warp] = 0.6f;
    controls.Update(inputs, false, 0.5f, 0.5f, knobs, cv);
    Require(Near(controls.GetChannel(0).controls[Controls::Warp], 0.5f),
            "filter settling without source movement does not activate a page");
    cv[Controls::Warp] = 0.03f;
    controls.Update(inputs, false, 0.5f, 0.5f, knobs, cv);
    Require(Near(controls.GetChannel(0).controls[Controls::Warp], 0.6f),
            "CV movement independently activates the combined value");
    controls.CycleMode(inputs);
    knobs[Controls::Warp] = 0.54f;
    cv[Controls::Warp] = -0.01f;
    controls.Update(inputs, false, 0.5f, 0.5f, knobs, cv);
    Require(Near(controls.GetChannel(1).controls[Controls::Warp], 0.6f),
            "opposing knob and CV movement still activates the control");
}

void TestMinimumGranularLoopLength()
{
    using Controls = aurora::dsp::KarmaControlState;
    using Looper = aurora::dsp::StereoLooper;
    constexpr std::size_t sampleRate = 48000;
    Require(Near(Controls::MapGranularLengthFrames(0.0f, sampleRate, sampleRate), 240.0f)
                && Near(Controls::MapGranularLengthFrames(0.5f, sampleRate, sampleRate),
                        12180.0f)
                && Near(Controls::MapGranularLengthFrames(1.0f, sampleRate, sampleRate),
                        48000.0f)
                && Near(Controls::MapGranularLengthFrames(0.0f, 120, sampleRate), 120.0f)
                && Near(Controls::MapGranularLengthFrames(0.0f, 0, sampleRate), 0.0f),
            "granular length spans five milliseconds through captured length");

    for (const auto mode : {Looper::WindowUpdateMode::Smooth,
                            Looper::WindowUpdateMode::Jump})
    {
        std::vector<float> left(sampleRate), right(sampleRate), input(16000, 0.0f);
        std::vector<float> outLeft(16000), outRight(16000);
        Looper looper;
        Require(looper.Initialize(left.data(), right.data(), sampleRate, sampleRate)
                    && looper.InitializeGranular(sampleRate),
                "minimum length looper initializes");
        std::fill(left.begin(), left.begin() + 240, 0.5f);
        looper.SetGranularEnabled(true);
        Looper::ChannelParameters params;
        params.length = 285.0f / sampleRate;
        params.regionLength = 1.0f;
        params.inputMonitorLevel = 0.0f;
        params.windowUpdateMode = mode;
        auto other = params;
        other.pan = 1.0f;
        looper.ProcessBlock(input.data(), input.data(), outLeft.data(), outRight.data(),
                            8000, params, other);
        params.length = Controls::MapGranularLengthFrames(0.0f, sampleRate, sampleRate)
                      / sampleRate;
        looper.ProcessBlock(input.data(), input.data(), outLeft.data(), outRight.data(),
                            16000, params, other);
        double mean = 0.0;
        for (std::size_t i = 8000; i < 16000; ++i)
            mean += outLeft[i];
        Require(mean / 8000.0 > 0.48,
                "five millisecond loop plays its selected region in smooth and jump modes");
    }
}

void TestJumpWindowTransitions()
{
    using Looper = aurora::dsp::StereoLooper;
    constexpr std::size_t frames = 48000;
    for (bool granular : {false, true})
    {
        std::vector<float> leftBuffer(frames), rightBuffer(frames);
        Looper looper;
        Require(looper.Initialize(leftBuffer.data(), rightBuffer.data(), frames, frames),
                "jump transition looper initializes");
        if (granular)
        {
            Require(looper.InitializeGranular(48000), "jump granular voice initializes");
            looper.SetGranularEnabled(true);
        }
        std::fill(leftBuffer.begin(), leftBuffer.end(), 0.5f);
        std::fill(rightBuffer.begin(), rightBuffer.end(), 0.5f);
        Looper::ChannelParameters left;
        left.windowUpdateMode = Looper::WindowUpdateMode::Jump;
        left.inputMonitorLevel = 0.0f;
        left.mix = 1.0f;
        auto right = left;
        right.pan = 1.0f;
        float silence = 0.0f, outLeft = 0.0f, outRight = 0.0f;
        auto sample = [&]() {
            looper.ProcessBlock(&silence, &silence, &outLeft, &outRight, 1, left, right);
            return outLeft;
        };
        for (int i = 0; i < 12000; ++i)
            sample();
        left.start = 0.1f;
        float previous = sample();
        float maxStep = 0.0f;
        for (int i = 0; i < 900; ++i)
        {
            if (i == 250)
                left.start = 0.2f;
            const float current = sample();
            maxStep = std::fmax(maxStep, std::fabs(current - previous));
            previous = current;
        }
        Require(maxStep < 0.01f,
                "changing window during jump fade-in does not cause a gain discontinuity");

        for (int i = 0; i < 1000; ++i)
            sample();
        float minOutput = 1.0f;
        for (int i = 0; i < 3000; ++i)
        {
            left.start = 0.2f + ((i / 300) % 2 == 0 ? 0.0002f : -0.0002f);
            left.length = (i / 300) % 2 == 0 ? 0.9998f : 1.0f;
            minOutput = std::fmin(minOutput, sample());
        }
        Require(minOutput > 0.48f,
                "sub-threshold jump window noise does not repeatedly fade the loop");

        left.start = 0.4f;
        for (int i = 0; i < 100; ++i)
            sample();
        previous = outLeft;
        left.windowUpdateMode = Looper::WindowUpdateMode::Smooth;
        maxStep = 0.0f;
        for (int i = 0; i < 300; ++i)
        {
            const float current = sample();
            maxStep = std::fmax(maxStep, std::fabs(current - previous));
            previous = current;
        }
        Require(maxStep < 0.01f,
                "switching to smooth mode during fade-out restores gain without a jump");

        std::fill(leftBuffer.begin(), leftBuffer.begin() + frames / 2, 0.25f);
        std::fill(leftBuffer.begin() + frames / 2, leftBuffer.end(), 0.75f);
        left.windowUpdateMode = Looper::WindowUpdateMode::Jump;
        left.start = 0.75f;
        left.length = 0.1f;
        left.speed = 0.0f;
        for (int i = 0; i < 12000; ++i)
            sample();
        Require(outLeft > 0.7f && outLeft < 0.8f,
                "jump settles on the latest requested window");
    }
}

void TestGranularSmoothWindowNoise()
{
    using Looper = aurora::dsp::StereoLooper;
    constexpr std::size_t frames = 48000;
    std::vector<float> leftA(frames), rightA(frames), leftB(frames), rightB(frames);
    Looper reference, noisy;
    Require(reference.Initialize(leftA.data(), rightA.data(), frames, frames)
                && noisy.Initialize(leftB.data(), rightB.data(), frames, frames)
                && reference.InitializeGranular(48000)
                && noisy.InitializeGranular(48000),
            "smooth window noise loopers initialize");
    for (std::size_t i = 0; i < frames; ++i)
        leftA[i] = leftB[i] = std::sin(2.0f * 3.14159265358979323846f * 440.0f
                                      * static_cast<float>(i) / 48000.0f);
    reference.SetGranularEnabled(true);
    noisy.SetGranularEnabled(true);
    Looper::ChannelParameters stable;
    stable.start = 0.5f;
    stable.inputMonitorLevel = 0.0f;
    auto jitter = stable;
    auto right = stable;
    right.pan = 1.0f;
    float input = 0.0f, refLeft = 0.0f, refRight = 0.0f;
    float actualLeft = 0.0f, actualRight = 0.0f;
    double error = 0.0, energy = 0.0;
    for (int i = 0; i < 96000; ++i)
    {
        jitter.start = i < 4800 ? 0.5f
                     : 0.5f + ((i / 64) % 2 ? 0.0001f : -0.0001f);
        reference.ProcessBlock(&input, &input, &refLeft, &refRight, 1, stable, right);
        noisy.ProcessBlock(&input, &input, &actualLeft, &actualRight, 1, jitter, right);
        if (i >= 48000)
        {
            const double difference = actualLeft - refLeft;
            error += difference * difference;
            energy += refLeft * refLeft;
        }
    }
    Require(std::sqrt(error / energy) < 0.02,
            "small Start noise away from minimum does not modulate granular playback");

    std::fill(leftB.begin(), leftB.begin() + frames / 2, 0.25f);
    std::fill(leftB.begin() + frames / 2, leftB.end(), 0.75f);
    jitter.length = 0.05f;
    jitter.speed = 0.0f;
    jitter.start = 0.1f;
    for (int i = 0; i < 12000; ++i)
        noisy.ProcessBlock(&input, &input, &actualLeft, &actualRight, 1, jitter, right);
    Require(actualLeft > 0.24f && actualLeft < 0.26f,
            "smooth Start reaches the first selected region");
    jitter.start = 0.8f;
    for (int i = 0; i < 12000; ++i)
        noisy.ProcessBlock(&input, &input, &actualLeft, &actualRight, 1, jitter, right);
    Require(actualLeft > 0.74f && actualLeft < 0.76f,
            "deliberate smooth Start movement reaches the new selected region");
}

void TestOptionsEntryPreservesNearbySettings()
{
    using Controls = aurora::dsp::KarmaControlState;
    aurora::dsp::GranularConfig config;
    config.grainDurationMs = 257.5f;
    config.positionSpreadMs = 125.0f;
    config.overlap = 2.0f;
    config.pitchSpreadSemitones = 6.0f;
    config.grainVolumeSpreadPercent = 50.0f;
    config.maxFrequencyHz = Controls::MapGrainFrequency(0.5f, false);
    Controls controls;
    controls.SetGranularDefaults(config);
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.505f, 0.505f, 0.505f,
                                            0.505f, 0.505f, 0.505f};
    controls.Initialize(inputs);
    for (int i = 0; i < 4; ++i)
        controls.CycleMode(inputs);
    for (int page = 0; page < 2; ++page)
    {
        controls.Update(inputs, false);
        const auto& channel = controls.GetChannel(page);
        Require(Near(channel.grainDurationMs, config.grainDurationMs)
                    && Near(channel.positionSpreadMs, config.positionSpreadMs)
                    && Near(channel.grainOverlap, config.overlap)
                    && Near(channel.pitchSpreadSemitones, config.pitchSpreadSemitones)
                    && Near(channel.grainVolumeSpreadPercent, config.grainVolumeSpreadPercent)
                    && Near(channel.maxFrequencyHz, config.maxFrequencyHz),
                "options page entry preserves nearby settings without tolerance jumps");
        controls.CycleMode(inputs);
    }
}

void TestOptionsScreenButtonGate()
{
    aurora::dsp::ScreenButtonGate gate;
    auto state = gate.Update(false, true, true);
    Require(state.record && state.erase, "normal screen passes buttons and gates");
    state = gate.Update(true, true, true);
    Require(!state.record && !state.erase, "options screen suppresses both controls");
    state = gate.Update(false, true, true);
    Require(!state.record && !state.erase,
            "controls held while leaving options remain suppressed");
    state = gate.Update(false, false, false);
    state = gate.Update(false, true, true);
    Require(state.record && state.erase, "controls rearm after release");
}

void TestInputMonitorAndRecordLevelControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f,
                                            0.5f, 0.5f, 0.5f};
    Controls controls;
    controls.Initialize(inputs);
    controls.SetGranularControlsEnabled(true);
    Require(Near(controls.GetChannel(0).inputRecordLevel, 0.8f),
            "input record level defaults to 80 percent");

    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).inputRecordLevel, 0.8f),
            "holding Shift without moving Mix preserves record level");
    inputs[Controls::Mix] = 0.7f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).inputRecordLevel, Controls::MapMix(0.7f)),
            "record level jumps on movement");
    inputs[Controls::Mix] = 0.9f;
    controls.Update(inputs, true);
    inputs[Controls::Mix] = 0.7f;
    controls.Update(inputs, true);
    const float expected = Controls::MapMix(0.7f);
    Require(Near(controls.GetChannel(0).inputRecordLevel, expected)
                && Near(controls.GetChannel(1).inputRecordLevel, expected),
            "Shift+Mix sets input record level for both channels in LR mode");
    Require(Near(controls.GetChannel(0).controls[Controls::Mix], 0.5f),
            "Shift+Mix does not change the live monitor control");
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).controls[Controls::Mix], 0.5f),
            "monitor level stays latched after Shift release");
    inputs[Controls::Mix] = 0.49f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).controls[Controls::Mix], 0.49f),
            "monitor level resumes after pickup");
    controls.CycleMode(inputs);
    inputs[Controls::Mix] = 0.9f;
    controls.Update(inputs, false);
    controls.Update(inputs, true);
    inputs[Controls::Mix] = 1.0f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).inputRecordLevel, 1.0f),
            "left record level jumps on movement");
    inputs[Controls::Mix] = 0.5f;
    controls.Update(inputs, true);
    inputs[Controls::Mix] = 1.0f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).inputRecordLevel, 1.0f)
                && Near(controls.GetChannel(1).inputRecordLevel, expected),
            "shifted record level applies only to the selected channel");

    Controls cv;
    float cvInputs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    cv.Initialize(cvInputs);
    cv.SetGranularControlsEnabled(true);
    cv.Update(cvInputs, true, 0.5f, 0.5f);
    cvInputs[Controls::Mix] = 0.9f;
    cv.Update(cvInputs, true, 0.5f, 0.5f);
    Require(Near(cv.GetChannel(0).inputRecordLevel, Controls::MapMix(0.9f))
                && cv.ShiftActionTriggeredThisUpdate(),
            "CV movement can pick up record level and consumes Shift");
    cv.Update(cvInputs, false, 0.5f, 0.5f);
    Require(Near(cv.GetChannel(0).controls[Controls::Mix], 0.5f),
            "CV-adjusted record level does not jump monitor on release");
}

void TestLooperInputAndRecordLevels()
{
    using Looper = aurora::dsp::StereoLooper;
    using Parameters = Looper::ChannelParameters;
    std::array<float, 8> leftBuffer{};
    std::array<float, 8> rightBuffer{};
    Looper looper;
    Require(looper.Initialize(leftBuffer.data(), rightBuffer.data(), 8, 8),
            "granular looper initializes buffers");
    Require(looper.InitializeGranular(48000),
            "granular voices initialize");
    looper.SetGranularEnabled(true);

    const float inputLeft[] = {0.8f};
    const float inputRight[] = {-0.8f};
    float outputLeft[1]{};
    float outputRight[1]{};
    Parameters left;
    left.length = 1.0f;
    left.regionLength = 1.0f;
    left.record = true;
    left.inputMonitorLevel = 1.5f;
    left.inputRecordLevel = 0.8f;
    auto right = left;
    right.pan = 1.0f;

    looper.ProcessBlock(inputLeft,
                        inputRight,
                        outputLeft,
                        outputRight,
                        1,
                        left,
                        right);
    Require(Near(leftBuffer[0], 0.64f) && Near(rightBuffer[0], -0.64f),
            "record level scales samples written to loop memory");
    Require(Near(outputLeft[0], 0.64f) && Near(outputRight[0], -0.64f),
            "record level scales live input during recording");
    left.record = false;
    left.loopLevel = 0.0f;
    right = left;
    right.pan = 1.0f;
    looper.ProcessBlock(inputLeft, inputRight, outputLeft, outputRight, 1,
                        left, right);
    Require(Near(outputLeft[0], 1.2f) && Near(outputRight[0], -1.2f),
            "monitor level resumes when recording stops");
}

void TestCaptureTransitions()
{
    aurora::dsp::RecordingCapture capture;
    std::size_t working = 0;
    auto result = capture.Update(true, false, false, 96, 1000, working);
    Require(result.fromStart && !result.finishCapturedWindow,
            "empty buffer starts a capture");
    capture.Update(true, false, true, 96, 1000, working);
    result = capture.Update(false, false, true, 96, 1000, working);
    Require(working == 0 && !result.finishCapturedWindow,
            "clear cancels an unfinished recording");
    capture.Update(true, false, false, 96, 1000, working);
    result = capture.Update(false, false, false, 96, 1000, working);
    Require(working == 96 && result.finishCapturedWindow,
            "capture after cancellation starts with a fresh duration");
    capture.Finish();
    capture.Update(true, true, false, 96, 1000, working);
    capture.Update(true, false, false, 96, 1000, working);
    result = capture.Update(false, false, false, 96, 1000, working);
    Require(working == 96 && result.finishCapturedWindow,
            "replacement recording retains the shift hold duration");
}

void TestGranularOverdubCapturesAtInputRate()
{
    using Looper = aurora::dsp::StereoLooper;
    using Parameters = Looper::ChannelParameters;
    std::array<float, 32> leftBuffer{};
    std::array<float, 32> rightBuffer{};
    Looper looper;
    Require(looper.Initialize(leftBuffer.data(),
                              rightBuffer.data(),
                              leftBuffer.size(),
                              leftBuffer.size()),
            "granular overdub looper initializes");
    Require(looper.InitializeGranular(48000),
            "granular overdub voices initialize");
    looper.SetGranularEnabled(true);

    const float inputLeft[] = {0.1f, 0.3f, -0.2f, 0.4f,
                               -0.1f, 0.2f, -0.4f, 0.5f};
    const float inputRight[] = {-0.1f, -0.3f, 0.2f, -0.4f,
                                0.1f, -0.2f, 0.4f, -0.5f};
    float outputLeft[8]{};
    float outputRight[8]{};
    Parameters left;
    left.length = 1.0f;
    left.regionLength = 1.0f;
    left.speed = 4.0f;
    left.record = true;
    left.recordFromStart = true;
    left.inputRecordLevel = 1.0f;
    auto right = left;

    looper.ProcessBlock(inputLeft,
                        inputRight,
                        outputLeft,
                        outputRight,
                        8,
                        left,
                        right);

    for (std::size_t frame = 0; frame < 8; ++frame)
        Require(Near(leftBuffer[frame], inputLeft[frame])
                    && Near(rightBuffer[frame], inputRight[frame]),
                "granular recording writes every input frame at playback speeds above unity");
}

void TestClearAndRecordAgain()
{
    using Looper = aurora::dsp::StereoLooper;
    using Capture = aurora::dsp::RecordingCapture;
    constexpr std::size_t capacity = 20000;
    constexpr std::size_t frames = 96;
    std::vector<float> leftBuffer(capacity), rightBuffer(capacity);
    std::array<float, frames> inputLeft{}, inputRight{}, outputLeft{}, outputRight{};
    inputLeft.fill(0.5f);
    inputRight.fill(-0.25f);
    Looper looper;
    Require(looper.Initialize(leftBuffer.data(), rightBuffer.data(), capacity, 0)
                && looper.InitializeGranular(48000),
            "clear and recapture looper initializes");
    looper.SetGranularEnabled(true);
    Capture capture;
    std::size_t working = 0;
    const auto block = [&](bool record, bool shift, bool clear) {
        const bool blocked = clear || looper.IsClearing();
        const auto result = capture.Update(record, shift, blocked,
                                           frames, capacity, working);
        Looper::ChannelParameters left;
        left.length = result.fromStart ? 1.0f
                    : static_cast<float>(working) / capacity;
        left.regionLength = result.fromStart ? 1.0f
                          : static_cast<float>(working) / capacity;
        left.record = record && !blocked;
        left.recordFromStart = result.fromStart;
        left.finishRecordAtFullWindow = result.finishCapturedWindow;
        left.clearAll = clear;
        left.inputMonitorLevel = 0.0f;
        auto right = left;
        right.pan = 1.0f;
        looper.ProcessBlock(inputLeft.data(), inputRight.data(),
                            outputLeft.data(), outputRight.data(), frames,
                            left, right);
        if (looper.TakeClearCompleted())
        {
            working = 0;
            capture.Reset();
            looper.StopPlayback();
        }
        if (result.finishCapturedWindow)
            capture.Finish();
    };

    block(true, false, false);
    block(false, false, false);
    Require(working == frames, "first recording captures its length");
    block(true, true, true);
    block(true, false, false);
    block(true, true, true);
    Require(working == 0, "clear completes despite a repeated clear press");
    block(true, false, false);
    block(true, false, false);
    block(false, false, false);
    Require(working == 2 * frames,
            "recording after clear captures only the new recording duration");
    Require(Near(leftBuffer[0], 0.4f) && Near(rightBuffer[0], -0.2f),
            "recording after clear writes new stereo samples");
    inputLeft.fill(0.0f);
    inputRight.fill(0.0f);
    bool heardLeft = false;
    bool heardRight = false;
    for (int i = 0; i < 20; ++i)
    {
        block(false, false, false);
        for (std::size_t frame = 0; frame < frames; ++frame)
        {
            heardLeft = heardLeft || std::fabs(outputLeft[frame]) > 0.01f;
            heardRight = heardRight || std::fabs(outputRight[frame]) > 0.01f;
        }
    }
    Require(heardLeft && heardRight, "new recording plays after clear");
}
}

int main()
{
    TestSettingsReset();
    TestStartup();
    TestUnityPitchContinuity();
    TestPitchAndSpeedAreIndependent();
    TestGranularConfig();
    TestGrainDurationControls();
    TestPositionControls();
    TestOverlapAndInterpolationControls();
    TestPitchControlsAndDetection();
    TestStereoSparseOverlapRouting();
    TestVolumeAndWindowControls();
    TestLiveVolumeAndWindow();
    TestLiveOverlapAndInterpolation();
    TestPositionAudio();
    TestLoopRelativePositionAudio();
    TestGrainDurationAudio();
    TestGrainFrequencyFilters();
    TestCreativeGrainControls();
    TestRandomizedGrainControls();
    TestFrequencyOptionsControls();
    TestLiveFrequencyChanges();
    TestFrequencyStereoRouting();
    TestCubicInterpolationAccuracy();
    TestConfiguredWindowAndOverlap();
    TestGranularControlRanges();
    TestGranularOptionsScreens();
    TestBothOptionsControls();
    TestOptionsReturnSpeedPitchPickup();
    TestEveryPlaybackControlPagePickup();
    TestPickupNearSavedValues();
    TestRawMovementActivation();
    TestMinimumGranularLoopLength();
    TestJumpWindowTransitions();
    TestGranularSmoothWindowNoise();
    TestOptionsEntryPreservesNearbySettings();
    TestOptionsScreenButtonGate();
    TestInputMonitorAndRecordLevelControls();
    TestLooperInputAndRecordLevels();
    TestGranularOverdubCapturesAtInputRate();
    TestCaptureTransitions();
    TestClearAndRecordAgain();
    std::cout << "Granular engine tests passed.\n";
}
