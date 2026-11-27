#include "aurora/dsp/GranularVoice.h"
#include "aurora/dsp/KarmaControlState.h"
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

void TestGranularControlRanges()
{
    using Controls = aurora::dsp::KarmaControlState;
    Require(Near(Controls::MapGranularSpeed(0.0f), -4.0f)
                && Near(Controls::MapGranularSpeed(0.5f), 0.0f)
                && Near(Controls::MapGranularSpeed(1.0f), 4.0f),
            "granular speed maps the full Blur travel to reverse and forward 4x");
    Require(Near(Controls::MapGranularLevel(0.0f), 0.0f)
                && Near(Controls::MapGranularLevel(0.5f), 1.0f)
                && Near(Controls::MapGranularLevel(1.0f), 2.0f),
            "granular level controls provide up to 2x gain");
    Require(Near(Controls::MapGranularPitchRatio(0.5f), 1.0f)
                && Near(Controls::MapGranularPitchRatio(0.0f), 0.125f)
                && Near(Controls::MapGranularPitchRatio(1.0f), 8.0f),
            "Reflect spans three octaves in either direction from unity");
}

void TestInputMonitorAndRecordLevelControls()
{
    using Controls = aurora::dsp::KarmaControlState;
    float inputs[Controls::ControlCount] = {0.5f, 0.5f, 0.5f,
                                            0.5f, 0.5f, 0.5f};
    Controls controls;
    controls.Initialize(inputs);
    controls.SetGranularControlsEnabled(true);
    Require(Near(controls.GetChannel(0).inputRecordLevel, 0.75f),
            "input record level defaults to the 3 o'clock setting");

    controls.Update(inputs, true);
    inputs[Controls::Mix] = 0.7f;
    controls.Update(inputs, true);
    Require(Near(controls.GetChannel(0).inputRecordLevel, 0.7f)
                && Near(controls.GetChannel(1).inputRecordLevel, 0.7f),
            "Shift+Mix sets input record level for both channels in LR mode");
    Require(Near(controls.GetChannel(0).controls[Controls::Mix], 0.5f),
            "Shift+Mix does not change the live monitor control");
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
    left.inputRecordLevel = 1.5f;
    auto right = left;
    right.pan = 1.0f;

    looper.ProcessBlock(inputLeft,
                        inputRight,
                        outputLeft,
                        outputRight,
                        1,
                        left,
                        right);
    Require(Near(leftBuffer[0], 1.2f) && Near(rightBuffer[0], -1.2f),
            "record level scales samples written to loop memory");
    Require(Near(outputLeft[0], 1.2f) && Near(outputRight[0], -1.2f),
            "monitor level scales live input during recording");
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
}

int main()
{
    TestUnityPitchContinuity();
    TestPitchAndSpeedAreIndependent();
    TestGranularControlRanges();
    TestInputMonitorAndRecordLevelControls();
    TestLooperInputAndRecordLevels();
    TestGranularOverdubCapturesAtInputRate();
    std::cout << "Granular engine tests passed.\n";
}
