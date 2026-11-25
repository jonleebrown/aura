#include "aurora/dsp/BungeeVoice.h"
#include "aurora/dsp/StereoLooper.h"

#include <cmath>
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

void TestBungeeReadsWindowAtRequestedSpeedAndPitch()
{
    constexpr std::size_t sampleRate = 48000;
    constexpr std::size_t loopFrames = sampleRate;
    std::vector<float> buffer(loopFrames);
    for (std::size_t frame = 0; frame < loopFrames; ++frame)
        buffer[frame] = 0.5f * std::sin(
            2.0 * 3.14159265358979323846 * 440.0 * frame / sampleRate);

    aurora::dsp::BungeeVoice voice;
    Require(voice.Initialize(static_cast<int>(sampleRate)),
            "Bungee voice initializes");
    constexpr double startPosition = 10000.0;
    voice.Reset(startPosition, 0.5f, 1.5f);

    std::size_t validSamples = 0;
    double firstPosition = 0.0;
    double lastPosition = 0.0;
    double energy = 0.0;
    for (std::size_t frame = 0; frame < 12000; ++frame)
    {
        aurora::dsp::BungeeVoice::OutputSample output;
        if (!voice.Pop(buffer.data(),
                       loopFrames,
                       0.0,
                       static_cast<double>(loopFrames),
                       0.5f,
                       1.5f,
                       output))
            continue;
        Require(std::isfinite(output.sample),
                "Bungee output contains only finite samples");
        if (validSamples == 0)
            firstPosition = output.position;
        lastPosition = output.position;
        energy += static_cast<double>(output.sample) * output.sample;
        ++validSamples;
    }

    Require(validSamples > 4000,
            "Bungee produces a sustained output stream after preroll");
    Require(std::fabs(firstPosition - startPosition) < 250.0,
            "Bungee output starts at the selected source position");
    Require(lastPosition > firstPosition + 1000.0,
            "Blur speed advances Bungee's source position");
    Require(energy / validSamples > 0.0001,
            "Bungee output is sourced from the recorded audio window");
}

void TestBungeeUnityPlaybackMatchesSourceWindow()
{
    constexpr std::size_t sampleRate = 48000;
    constexpr std::size_t loopFrames = sampleRate;
    constexpr double pi = 3.14159265358979323846;
    std::vector<float> buffer(loopFrames);
    uint32_t randomState = 0x12345678U;
    for (std::size_t frame = 0; frame < loopFrames; ++frame)
    {
        randomState = randomState * 1664525U + 1013904223U;
        const float noise = static_cast<float>(randomState >> 8)
                          / 8388608.0f - 1.0f;
        const double time = static_cast<double>(frame) / sampleRate;
        buffer[frame] = 0.2f * std::sin(2.0 * pi * 220.0 * time)
                      + 0.15f * std::sin(2.0 * pi * 997.0 * time)
                      + 0.05f * noise;
    }

    aurora::dsp::BungeeVoice voice;
    Require(voice.Initialize(static_cast<int>(sampleRate)),
            "Bungee voice initializes for unity-fidelity check");
    constexpr double startPosition = 12000.0;
    voice.Reset(startPosition, 1.0f, 1.0f);

    double errorEnergy = 0.0;
    double sourceEnergy = 0.0;
    std::size_t comparedSamples = 0;
    for (std::size_t frame = 0; frame < 12000; ++frame)
    {
        aurora::dsp::BungeeVoice::OutputSample output;
        if (!voice.Pop(buffer.data(),
                       loopFrames,
                       0.0,
                       static_cast<double>(loopFrames),
                       1.0f,
                       1.0f,
                       output))
            continue;

        const auto first = static_cast<std::size_t>(output.position);
        const auto second = (first + 1) % loopFrames;
        const float fraction = static_cast<float>(output.position - first);
        const float expected = buffer[first]
                             + (buffer[second] - buffer[first]) * fraction;
        const double error = output.sample - expected;
        errorEnergy += error * error;
        sourceEnergy += static_cast<double>(expected) * expected;
        ++comparedSamples;
    }

    Require(comparedSamples > 8000,
            "unity Bungee playback produces a sustained output stream");
    const double normalizedError =
        std::sqrt(errorEnergy / sourceEnergy);
    std::cout << "Unity Bungee normalized source error: "
              << normalizedError << '\n';
    Require(normalizedError <= 0.01,
            "unity Bungee output closely matches its requested source window");
}

void TestBungeeWrapsInsideSelectedWindowInReverse()
{
    constexpr std::size_t sampleRate = 48000;
    constexpr std::size_t regionFrames = sampleRate;
    constexpr std::size_t windowStart = 12000;
    constexpr std::size_t windowFrames = 16000;
    std::vector<float> buffer(regionFrames, -0.25f);
    for (std::size_t frame = windowStart;
         frame < windowStart + windowFrames;
         ++frame)
        buffer[frame] = 0.25f;

    aurora::dsp::BungeeVoice voice;
    Require(voice.Initialize(static_cast<int>(sampleRate)),
            "Bungee voice initializes for selected-window playback");
    const double startPosition = 2000.0;
    voice.Reset(startPosition, -0.5f, 0.75f);

    std::size_t validSamples = 0;
    double firstPosition = 0.0;
    double lastPosition = 0.0;
    double sum = 0.0;
    for (std::size_t frame = 0; frame < 10000; ++frame)
    {
        aurora::dsp::BungeeVoice::OutputSample output;
        if (!voice.Pop(buffer.data(),
                       regionFrames,
                       static_cast<double>(windowStart),
                       static_cast<double>(windowFrames),
                       -0.5f,
                       0.75f,
                       output))
            continue;
        Require(std::isfinite(output.sample),
                "reverse Bungee output contains only finite samples");
        if (validSamples == 0)
            firstPosition = output.position;
        lastPosition = output.position;
        sum += output.sample;
        ++validSamples;
    }

    Require(validSamples > 3000,
            "reverse Bungee produces a sustained output stream");
    Require(std::fabs(firstPosition - startPosition) < 250.0,
            "reverse Bungee begins at the requested window position");
    double reverseDistance = firstPosition - lastPosition;
    if (reverseDistance < 0.0)
        reverseDistance += windowFrames;
    Require(std::fabs(reverseDistance - 0.5 * (validSamples - 1)) < 300.0,
            "negative Blur speed moves backward and wraps inside the window");
    Require(sum / validSamples > 0.05,
            "Bungee reads the selected window rather than adjacent buffer audio");
}

void TestLooperReturnsBungeeOutputWithoutNativePlayback()
{
    constexpr std::size_t sampleRate = 48000;
    std::vector<float> leftBuffer(sampleRate);
    std::vector<float> rightBuffer(sampleRate);
    aurora::dsp::StereoLooper looper;
    Require(looper.Initialize(leftBuffer.data(),
                              rightBuffer.data(),
                              sampleRate,
                              sampleRate),
            "looper initializes its Bungee voices");
    for (std::size_t frame = 0; frame < sampleRate; ++frame)
    {
        leftBuffer[frame] = 0.5f * std::sin(
            2.0 * 3.14159265358979323846 * 330.0 * frame / sampleRate);
        rightBuffer[frame] = -leftBuffer[frame];
    }

    aurora::dsp::StereoLooper::ChannelParameters left;
    left.length = 1.0f;
    left.regionLength = 1.0f;
    left.speed = 0.75f;
    left.pitch = 1.25f;
    left.inputLevel = 0.0f;
    left.loopLevel = 1.0f;
    auto right = left;
    std::vector<float> inputLeft(12000, 0.0f);
    std::vector<float> inputRight(12000, 0.0f);
    std::vector<float> outputLeft(inputLeft.size());
    std::vector<float> outputRight(inputLeft.size());
    looper.ProcessBlock(inputLeft.data(),
                        inputRight.data(),
                        outputLeft.data(),
                        outputRight.data(),
                        inputLeft.size(),
                        left,
                        right);

    double energy = 0.0;
    for (std::size_t frame = 0; frame < outputLeft.size(); ++frame)
    {
        Require(std::isfinite(outputLeft[frame])
                    && std::isfinite(outputRight[frame]),
                "looper returns finite Bungee output");
        energy += static_cast<double>(outputLeft[frame]) * outputLeft[frame];
    }
    Require(energy / outputLeft.size() > 0.0001,
            "loop return is synthesized by Bungee when input is muted");
}
}

int main()
{
    TestBungeeReadsWindowAtRequestedSpeedAndPitch();
    TestBungeeUnityPlaybackMatchesSourceWindow();
    TestBungeeWrapsInsideSelectedWindowInReverse();
    TestLooperReturnsBungeeOutputWithoutNativePlayback();
    return 0;
}
