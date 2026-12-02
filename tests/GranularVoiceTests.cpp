#include "aurora/dsp/GranularVoice.h"
#include "aurora/dsp/KarmaControlState.h"
#include "aurora/dsp/RecordingCapture.h"
#include "aurora/dsp/ScreenButtonGate.h"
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
        "{\"settings\":{\"overlap\":3.01}}",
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
    aurora::dsp::GranularConfig config;
    config.grainDurationMs = 75.0f;
    config.grainDurationVariationPercent = 30.0f;
    Controls controls;
    controls.SetGranularDefaults(config);
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    controls.Initialize(inputs);
    for (int i = 0; i < 3; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainDurationMs, 75.0f)
                && Near(controls.GetChannel(1).grainDurationMs, 75.0f),
            "options begin at USB duration and wait for pickup");
    inputs[Controls::Warp] = 0.7f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainDurationMs, Controls::MapGrainDuration(0.7f))
                && Near(controls.GetChannel(1).grainDurationMs, 75.0f),
            "crossing duration pickup changes only left");
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainDurationVariationPercent, 30.0f),
            "shift press preserves duration variation");
    inputs[Controls::Warp] = 0.2f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainDurationVariationPercent, 20.0f)
                && Near(controls.GetChannel(1).grainDurationVariationPercent, 30.0f)
                && controls.ShiftActionTriggeredThisUpdate(),
            "shifted pickup changes only left variation and consumes Shift");
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainDurationMs, Controls::MapGrainDuration(0.7f)),
            "releasing Shift does not jump duration");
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
            "Warp reaches 1000 ms at maximum");
}

void TestPositionControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    aurora::dsp::GranularConfig config;
    Require(config.Parse("{\"settings\":{\"position-spread-ms\":25,"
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
    for (int i = 0; i < 3; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).positionSpreadMs, 25.0f),
            "spread waits for pickup");
    inputs[Controls::Blur] = 0.4f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).positionSpreadMs, 100.0f)
                && Near(controls.GetChannel(1).positionSpreadMs, 25.0f),
            "spread pickup updates only left channel");
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainAlignmentMs, 2.0f),
            "shift alone preserves alignment");
    inputs[Controls::Blur] = 0.1f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).grainAlignmentMs, 1.0f)
                && Near(controls.GetChannel(1).grainAlignmentMs, 2.0f)
                && controls.ShiftActionTriggeredThisUpdate(),
            "alignment pickup updates only left channel and consumes shift");
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).positionSpreadMs, 100.0f),
            "releasing shift does not jump spread");
    controls.CycleMode(inputs);
    inputs[Controls::Blur] = 0.0f;
    controls.Update(inputs, false);
    inputs[Controls::Blur] = 1.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).positionSpreadMs, 250.0f)
                && Near(controls.GetChannel(0).positionSpreadMs, 100.0f),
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
    for (int i = 0; i < 3; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainOverlap, 2.4f)
                && controls.GetChannel(0).grainInterpolation == 1,
            "options begin with configured overlap and interpolation");
    inputs[Controls::Mix] = 0.5f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainOverlap, 2.4f),
            "overlap is unchanged before pickup");
    inputs[Controls::Mix] = 0.95f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainOverlap, Controls::MapGrainOverlap(0.95f))
                && Near(controls.GetChannel(1).grainOverlap, 2.4f),
            "overlap pickup updates only left channel");
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainInterpolation == 1,
            "holding Shift alone preserves interpolation");
    inputs[Controls::Mix] = 0.1f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainInterpolation == 1
                && controls.GetChannel(1).grainInterpolation == 1
                && controls.ShiftActionTriggeredThisUpdate(),
            "shifted pickup reaches cubic");
    inputs[Controls::Mix] = 0.4f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainInterpolation == 0,
            "middle range selects linear");
    inputs[Controls::Mix] = 0.71f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainInterpolation == 2,
            "upper range selects nearest");
    inputs[Controls::Mix] = 0.65f;
    controls.Update(inputs, true);
    Require(controls.GetChannel(0).grainInterpolation == 2,
            "interpolation hysteresis holds nearest near boundary");
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainOverlap, Controls::MapGrainOverlap(0.95f)),
            "releasing Shift does not jump overlap");
    controls.CycleMode(inputs);
    inputs[Controls::Mix] = 1.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).grainOverlap, 3.0f)
                && Near(controls.GetChannel(0).grainOverlap, Controls::MapGrainOverlap(0.95f)),
            "right screen independently reaches maximum overlap");
    inputs[Controls::Mix] = 0.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).grainOverlap, 0.05f),
            "minimum overlap is reachable");
}

void TestPitchAndStereoSpreadControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    aurora::dsp::GranularConfig config;
    Require(config.Parse("{\"settings\":{\"pitch-spread-semitones\":3,"
                         "\"stereo-spread-percent\":25}}")
                && Near(config.pitchSpreadSemitones, 3.0f)
                && Near(config.stereoSpreadPercent, 25.0f),
            "spread defaults parse");
    const char* invalid[] = {
        "{\"settings\":{\"pitch-spread-semitones\":-0.1}}",
        "{\"settings\":{\"pitch-spread-semitones\":12.1}}",
        "{\"settings\":{\"stereo-spread-percent\":-1}}",
        "{\"settings\":{\"stereo-spread-percent\":101}}",
        "{\"settings\":{\"pitch-spread-semitones\":1,\"pitch-spread-semitones\":2}}",
        "{\"settings\":{\"stereo-spread-percent\":1,\"stereo-spread-percent\":2}}"
    };
    for (const char* text : invalid)
        Require(!config.Parse(text) && Near(config.pitchSpreadSemitones, 3.0f)
                    && Near(config.stereoSpreadPercent, 25.0f),
                "invalid spread config is rejected without partial changes");
    aurora::dsp::GranularConfig endpoints;
    Require(endpoints.Parse("{\"settings\":{\"pitch-spread-semitones\":12,"
                            "\"stereo-spread-percent\":100}}")
                && Near(endpoints.pitchSpreadSemitones, 12.0f)
                && Near(endpoints.stereoSpreadPercent, 100.0f)
                && endpoints.Parse("{\"settings\":{}}")
                && Near(endpoints.pitchSpreadSemitones, 0.0f)
                && Near(endpoints.stereoSpreadPercent, 0.0f),
            "spread bounds and omitted defaults are accepted");
    Controls controls;
    controls.SetGranularDefaults(config);
    controls.SetGranularControlsEnabled(true);
    float inputs[Controls::ControlCount] = {0.5f, 0.1f, 0.5f, 0.5f, 0.5f, 0.5f};
    controls.Initialize(inputs);
    for (int i = 0; i < 3; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    inputs[Controls::Time] = 0.2f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).pitchSpreadSemitones, 3.0f),
            "pitch spread waits for pickup");
    inputs[Controls::Time] = 0.5f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).pitchSpreadSemitones, 6.0f)
                && Near(controls.GetChannel(1).pitchSpreadSemitones, 3.0f)
                && Near(controls.GetChannel(0).controls[Controls::Time], 0.1f),
            "pitch pickup affects only selected channel, not loop length");
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).stereoSpreadPercent, 25.0f),
            "holding Shift alone preserves stereo spread");
    inputs[Controls::Time] = 0.0f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).stereoSpreadPercent, 0.0f)
                && Near(controls.GetChannel(1).stereoSpreadPercent, 25.0f)
                && controls.ShiftActionTriggeredThisUpdate(),
            "shifted pickup changes only left stereo spread and consumes Shift");
    inputs[Controls::Time] = 1.0f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).stereoSpreadPercent, 100.0f),
            "stereo spread reaches maximum");
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).pitchSpreadSemitones, 6.0f),
            "releasing Shift does not jump pitch spread");
    controls.CycleMode(inputs);
    inputs[Controls::Time] = 0.0f;
    controls.Update(inputs, false);
    inputs[Controls::Time] = 1.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).pitchSpreadSemitones, 12.0f)
                && Near(controls.GetChannel(0).pitchSpreadSemitones, 6.0f),
            "right screen independently reaches maximum pitch spread");
    inputs[Controls::Time] = 0.0f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(1).pitchSpreadSemitones, 0.0f),
            "pitch spread reaches zero");
}

void TestPitchAndStereoSpreadAudio()
{
    using Voice = aurora::dsp::GranularVoice;
    constexpr float pi = 3.14159265358979323846f;
    std::vector<float> loop(48000);
    for (std::size_t i = 0; i < loop.size(); ++i)
        loop[i] = std::sin(2.0f * pi * 997.0f * i / 48000.0f);
    aurora::dsp::GranularConfig config;
    config.grainDurationMs = 500.0f;
    config.overlap = 1.0f;
    config.pitchSpreadSemitones = 12.0f;
    config.stereoSpreadPercent = 100.0f;
    Voice spread, reference;
    Require(spread.Initialize(48000, config), "spread voice initializes");
    config.pitchSpreadSemitones = 0.0f;
    config.stereoSpreadPercent = 0.0f;
    Require(reference.Initialize(48000, config), "reference voice initializes");
    uint32_t pitchSeed = 0xAD90777Du;
    uint32_t panSeed = 0x7E95761Eu;
    const auto unit = [](uint32_t& state) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) * (1.0f / 16777215.0f);
    };
    const float ratio = std::pow(2.0f, 2.0f * unit(pitchSeed) - 1.0f);
    const float pan = unit(panSeed) * pi * 0.5f;
    float a = 0.0f, b = 0.0f;
    for (int i = 0; i < 5000; ++i)
    {
        float opposite = -1.0f, referenceOpposite = -1.0f;
        const float basePitch = i < 2500 ? 1.0f : 1.5f;
        const float home = spread.Process(loop.data(), loop.size(), 0, loop.size(),
                                          a, 0, basePitch, &opposite);
        const float mono = reference.Process(loop.data(), loop.size(), 0, loop.size(),
                                             b, 0, ratio * basePitch, &referenceOpposite);
        Require(Near(home, mono * std::cos(pan), 0.00005f)
                    && Near(opposite, mono * std::sin(pan), 0.00005f)
                    && referenceOpposite == 0.0f,
                "new grain uses bounded pitch and equal-power stereo pan");
        if (i == 500)
            spread.SetPitchAndStereoSpread(0.0f, 0.0f);
    }

    Voice changed, zero;
    config.pitchSpreadSemitones = 12.0f;
    config.stereoSpreadPercent = 100.0f;
    Require(changed.Initialize(48000, config), "live spread voice initializes");
    config.pitchSpreadSemitones = 0.0f;
    config.stereoSpreadPercent = 0.0f;
    Require(zero.Initialize(48000, config), "zero spread reference initializes");
    a = 0.0f;
    b = 0.0f;
    float cross;
    changed.Process(loop.data(), loop.size(), 0, loop.size(), a, 0, 1, &cross);
    zero.Process(loop.data(), loop.size(), 0, loop.size(), b, 0, 1);
    changed.SetPitchAndStereoSpread(0.0f, 0.0f);
    for (int i = 1; i < 30000; ++i)
    {
        const float actual = changed.Process(loop.data(), loop.size(), 0, loop.size(),
                                             a, 0, 1, &cross);
        const float expected = zero.Process(loop.data(), loop.size(), 0, loop.size(),
                                            b, 0, 1);
        if (i > 24050)
            Require(Near(actual, expected, 0.00001f) && cross == 0.0f,
                    "new grains use zero spreads after old grain finishes");
    }

    Voice left, right;
    config.pitchSpreadSemitones = 12.0f;
    config.stereoSpreadPercent = 100.0f;
    Require(left.Initialize(48000, config) && right.Initialize(48000, config),
            "independent spread voices initialize");
    right.SetSpreadSeeds(0xD1B54A35u, 0x94D049BBu);
    float l = 0.0f, r = 0.0f;
    double difference = 0.0;
    for (int i = 0; i < 5000; ++i)
    {
        float lc, rc;
        const float lh = left.Process(loop.data(), loop.size(), 0, loop.size(), l, 0, 1, &lc);
        const float rh = right.Process(loop.data(), loop.size(), 0, loop.size(), r, 0, 1, &rc);
        difference += std::fabs(lh - rh) + std::fabs(lc - rc);
    }
    Require(difference > 10.0, "channel spread sequences are independent");
}

void TestStereoSpreadRouting()
{
    using Looper = aurora::dsp::StereoLooper;
    constexpr std::size_t frames = 8000;
    std::vector<float> leftBuffer(frames), rightBuffer(frames);
    Looper looper;
    Require(looper.Initialize(leftBuffer.data(), rightBuffer.data(), frames, frames)
                && looper.InitializeGranular(48000),
            "stereo spread looper initializes");
    std::fill(leftBuffer.begin(), leftBuffer.end(), 0.5f);
    looper.SetGranularEnabled(true);
    looper.SetGranularPitchAndStereoSpread(0, 0.0f, 100.0f);
    std::vector<float> leftInput(frames, 0.0f), rightInput(frames, 0.0f);
    std::vector<float> leftOutput(frames), rightOutput(frames);
    Looper::ChannelParameters left;
    left.inputMonitorLevel = 0.0f;
    auto right = left;
    right.pan = 1.0f;
    looper.ProcessBlock(leftInput.data(), rightInput.data(), leftOutput.data(),
                        rightOutput.data(), frames, left, right);
    double home = 0.0, opposite = 0.0;
    for (std::size_t i = 0; i < frames; ++i)
    {
        home += std::fabs(leftOutput[i]);
        opposite += std::fabs(rightOutput[i]);
    }
    Require(home > 100.0 && opposite > 100.0,
            "left grains reach both physical outputs");
    const float previousOpposite = rightOutput[frames - 1];
    left.erase = true;
    looper.ProcessBlock(leftInput.data(), rightInput.data(), leftOutput.data(),
                        rightOutput.data(), 1, left, right);
    Require(previousOpposite > 0.01f
                && rightOutput[0] > previousOpposite * 0.95f
                && rightOutput[0] < previousOpposite,
            "erase fades the opposite wet output rather than cutting it");
    left.erase = false;
    left.record = true;
    left.inputRecordLevel = 0.8f;
    leftInput[0] = 0.5f;
    looper.ProcessBlock(leftInput.data(), rightInput.data(), leftOutput.data(),
                        rightOutput.data(), 1, left, right);
    Require(Near(leftOutput[0], 0.4f) && Near(rightOutput[0], 0.0f),
            "record monitor remains on home output despite spread");
    left.record = false;
    left.loopLevel = 0.0f;
    left.inputMonitorLevel = 1.0f;
    looper.ProcessBlock(leftInput.data(), rightInput.data(), leftOutput.data(),
                        rightOutput.data(), 1, left, right);
    Require(Near(leftOutput[0], 0.5f) && Near(rightOutput[0], 0.0f),
            "dry monitoring is not spread");
    looper.Clear();
    std::fill(rightBuffer.begin(), rightBuffer.end(), 0.5f);
    looper.SetGranularPitchAndStereoSpread(0, 0.0f, 0.0f);
    looper.SetGranularPitchAndStereoSpread(1, 0.0f, 100.0f);
    std::fill(leftInput.begin(), leftInput.end(), 0.0f);
    left.inputMonitorLevel = 0.0f;
    left.loopLevel = 1.0f;
    looper.ProcessBlock(leftInput.data(), rightInput.data(), leftOutput.data(),
                        rightOutput.data(), frames, left, right);
    home = 0.0;
    opposite = 0.0;
    for (std::size_t i = 0; i < frames; ++i)
    {
        home += std::fabs(rightOutput[i]);
        opposite += std::fabs(leftOutput[i]);
    }
    Require(home > 100.0 && opposite > 100.0,
            "right grains reach both physical outputs");
    right.loopLevel = 0.0f;
    looper.ProcessBlock(leftInput.data(), rightInput.data(), leftOutput.data(),
                        rightOutput.data(), 1, left, right);
    Require(Near(leftOutput[0], 0.0f) && Near(rightOutput[0], 0.0f),
            "loop level mutes both wet routes");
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
    for (int i = 0; i < 3; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    inputs[Controls::Reflect] = 0.2f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).grainVolumeSpreadPercent, 25.0f),
            "volume waits for pickup");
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
        for (int i = 0; i < 3; ++i)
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
    aurora::dsp::GranularVoice baseline, spread, aligned;
    Require(baseline.Initialize(48000, config), "baseline position voice initializes");
    config.positionSpreadMs = 5.0f;
    Require(spread.Initialize(48000, config), "spread voice initializes");
    config.grainAlignmentMs = 3.0f;
    Require(aligned.Initialize(48000, config), "alignment voice initializes");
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

void TestGrainDurationAudio()
{
    using Voice = aurora::dsp::GranularVoice;
    Require(Near(Voice::VaryDuration(60.0f, 50.0f, 0.0f), 30.0f)
                && Near(Voice::VaryDuration(60.0f, 50.0f, 0.5f), 60.0f)
                && Near(Voice::VaryDuration(60.0f, 50.0f, 1.0f), 90.0f)
                && Near(Voice::VaryDuration(60.0f, 100.0f, 0.0f), 2.0f)
                && Near(Voice::VaryDuration(1000.0f, 100.0f, 1.0f), 2000.0f),
            "variation spans the configured range with bounded durations");
    std::vector<float> loop(48000, 0.5f);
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
    Require(Near(Controls::MapGrainDuration(0.0f), 2.0f)
                && Near(Controls::MapGrainDuration(1.0f), 1000.0f, 0.001f)
                && Near(Controls::MapGrainDuration(0.5f), std::sqrt(2000.0f), 0.001f)
                && Near(Controls::GrainDurationPickup(60.0f),
                        std::log(30.0f) / std::log(500.0f))
                && Near(Controls::MapGrainOverlap(0.0f), 0.05f)
                && Near(Controls::MapGrainOverlap(0.5f), 0.25f)
                && Near(Controls::MapGrainOverlap(1.0f), 3.0f)
                && Near(Controls::GrainOverlapPickup(0.05f), 0.0f)
                && Near(Controls::GrainOverlapPickup(0.25f), 0.5f)
                && Near(Controls::GrainOverlapPickup(3.0f), 1.0f),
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
    for (int i = 0; i < 3; ++i)
        controls.CycleMode(inputs);
    controls.Update(inputs, false);
    inputs[Controls::Atmosphere] = 0.5f;
    controls.Update(inputs, false);
    Require(Near(controls.GetChannel(0).maxFrequencyHz, 15000.0f),
            "maximum frequency waits for pickup");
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
    for (int i = 0; i < 3; ++i)
        edge.CycleMode(values);
    values[Controls::Atmosphere] = 0.99f;
    edge.Update(values, false);
    Require(Near(edge.GetChannel(0).maxFrequencyHz, 20000.0f, 0.01f),
            "maximum frequency endpoint is distinct from bypass");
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
    for (int i = 0; i < 3; ++i)
        bypass.CycleMode(values);
    bypass.Update(values, false);
    Require(bypass.GetChannel(0).maxFrequencyHz == 0.0f,
            "bypassed maximum does not engage at nearby enabled endpoint");
    values[Controls::Atmosphere] = 1.0f;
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
    Require(controls.GetMode() == Controls::Mode::LeftOptions
                && controls.IsOptionsScreen()
                && !controls.IsChannelActive(0) && !controls.IsChannelActive(1),
            "R cycles to L options without selecting recording channels");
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
    Require(Near(controls.GetChannel(0).controls[Controls::Warp], left.controls[Controls::Warp])
                && Near(controls.GetChannel(1).controls[Controls::Warp], right.controls[Controls::Warp]),
            "LR controls wait for pickup after options");

    Controls direct;
    direct.Initialize(inputs);
    direct.CycleMode(inputs);
    direct.CycleMode(inputs);
    direct.CycleMode(inputs);
    Require(direct.GetMode() == Controls::Mode::Both,
            "non-granular firmware retains its original three-screen cycle");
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
                && Near(controls.GetChannel(1).controls[Controls::Blur], 0.7f)
                && Near(controls.GetChannel(0).controls[Controls::Reflect], 0.4f)
                && Near(controls.GetChannel(1).controls[Controls::Reflect], 0.8f),
            "each channel picks up independently when combined input crosses its value");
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
    for (int i = 0; i < 3; ++i)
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
        Require(Near(controls.GetChannel(1).controls[control], 0.2f),
                "R setting stays unchanged before pickup");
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
        inputs[control] = 0.8f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[control], 0.3f)
                    && Near(controls.GetChannel(1).controls[control], 0.7f),
                "LR entry and movement above both pickups preserve both values");
        inputs[control] = 0.65f;
        controls.Update(inputs, false);
        Require(Near(controls.GetChannel(0).controls[control], 0.3f)
                    && Near(controls.GetChannel(1).controls[control], 0.65f),
                "LR picks up right independently");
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
    values[Controls::Time] = 0.504f;
    nearby.Update(values, false);
    Require(Near(nearby.GetChannel(0).controls[Controls::Time], 0.504f),
            "moving toward a nearby saved value acquires pickup");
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
    for (int i = 0; i < 3; ++i)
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
    Require(Near(controls.GetChannel(0).inputRecordLevel, 0.8f),
            "record level waits for pickup");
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
    Require(Near(controls.GetChannel(0).inputRecordLevel, expected),
            "left record level also waits for pickup");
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
    TestUnityPitchContinuity();
    TestPitchAndSpeedAreIndependent();
    TestGranularConfig();
    TestGrainDurationControls();
    TestPositionControls();
    TestOverlapAndInterpolationControls();
    TestPitchAndStereoSpreadControls();
    TestPitchAndStereoSpreadAudio();
    TestStereoSpreadRouting();
    TestVolumeAndWindowControls();
    TestLiveVolumeAndWindow();
    TestLiveOverlapAndInterpolation();
    TestPositionAudio();
    TestGrainDurationAudio();
    TestGrainFrequencyFilters();
    TestCreativeGrainControls();
    TestFrequencyOptionsControls();
    TestLiveFrequencyChanges();
    TestFrequencyStereoRouting();
    TestCubicInterpolationAccuracy();
    TestConfiguredWindowAndOverlap();
    TestGranularControlRanges();
    TestGranularOptionsScreens();
    TestOptionsReturnSpeedPitchPickup();
    TestEveryPlaybackControlPagePickup();
    TestPickupNearSavedValues();
    TestMinimumGranularLoopLength();
    TestOptionsEntryPreservesNearbySettings();
    TestOptionsScreenButtonGate();
    TestInputMonitorAndRecordLevelControls();
    TestLooperInputAndRecordLevels();
    TestGranularOverdubCapturesAtInputRate();
    TestCaptureTransitions();
    TestClearAndRecordAgain();
    std::cout << "Granular engine tests passed.\n";
}
