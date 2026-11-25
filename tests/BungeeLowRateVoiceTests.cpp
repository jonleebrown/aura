#include "aurora/dsp/BungeeVoice.h"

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

void TestLowRateGranularVoiceReconstructsAtHardwareRate()
{
    constexpr std::size_t sampleRate = 48000;
    constexpr std::size_t loopFrames = sampleRate;
    constexpr double pi = 3.14159265358979323846;
    std::vector<float> buffer(loopFrames);
    for (std::size_t frame = 0; frame < loopFrames; ++frame)
        buffer[frame] = 0.4f * std::sin(
            2.0 * pi * 440.0 * static_cast<double>(frame) / sampleRate);

    aurora::dsp::BungeeVoice voice;
    Require(voice.Initialize(static_cast<int>(sampleRate)),
            "low-rate granular voice initializes");
    constexpr double startPosition = 10000.0;
    voice.Reset(startPosition, 1.0f, 1.0f);

    std::size_t validSamples = 0;
    double firstPosition = 0.0;
    double lastPosition = 0.0;
    double energy = 0.0;
    double errorEnergy = 0.0;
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

        Require(std::isfinite(output.sample),
                "low-rate output contains only finite samples");
        if (validSamples == 0)
            firstPosition = output.position;
        lastPosition = output.position;
        energy += static_cast<double>(output.sample) * output.sample;
        const auto first = static_cast<std::size_t>(output.position);
        const auto second = (first + 1) % loopFrames;
        const float fraction = static_cast<float>(output.position - first);
        const float expected = buffer[first]
                             + (buffer[second] - buffer[first]) * fraction;
        const double error = output.sample - expected;
        errorEnergy += error * error;
        ++validSamples;
    }

    Require(validSamples > 10000,
            "low-rate granular voice produces sustained 48 kHz output");
    Require(std::fabs(firstPosition - startPosition) < 2.0,
            "low-rate output starts near the selected source position");
    Require(lastPosition > firstPosition + 10000.0,
            "low-rate output position advances at unity speed");
    Require(energy / validSamples > 0.01,
            "low-rate output retains the loop signal");
    const double normalizedError = std::sqrt(errorEnergy / energy);
    std::cout << "Low-rate normalized source error: "
              << normalizedError << '\n';
    Require(normalizedError < 0.06,
            "low-rate unity output preserves in-band source audio");
}
}

int main()
{
    TestLowRateGranularVoiceReconstructsAtHardwareRate();
    return 0;
}
