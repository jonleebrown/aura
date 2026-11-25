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

void TestBackgroundProducerFeedsAudioConsumer()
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
            "asynchronous low-rate voice initializes");
    voice.ConfigureAsync(buffer.data(), loopFrames, 0.0, loopFrames,
                         1.0f, 1.0f);
    voice.Reset(10000.0, 1.0f, 1.0f);
    voice.SetAsyncEnabled(true);

    std::size_t validSamples = 0;
    double firstPosition = 0.0;
    double lastPosition = 0.0;
    double energy = 0.0;
    for (std::size_t frame = 0; frame < 12000; ++frame)
    {
        voice.ProcessBackground();
        aurora::dsp::BungeeVoice::OutputSample output;
        if (!voice.Pop(nullptr, 0, 0.0, 0.0, 1.0f, 1.0f, output))
            continue;

        Require(std::isfinite(output.sample),
                "asynchronous output contains only finite samples");
        if (validSamples == 0)
            firstPosition = output.position;
        lastPosition = output.position;
        energy += static_cast<double>(output.sample) * output.sample;
        ++validSamples;
    }

    Require(validSamples > 10000,
            "background producer supplies sustained audio");
    Require(std::fabs(firstPosition - 10000.0) < 2.0,
            "asynchronous output begins near reset position");
    Require(lastPosition > firstPosition + 10000.0,
            "asynchronous output position advances");
    Require(energy / validSamples > 0.01,
            "asynchronous output retains signal energy");
    Require(voice.AsyncUnderruns() == 0,
            "test worker keeps the output queue supplied");

    voice.SetAsyncEnabled(false);
    Require(voice.AsyncQueuedSamples() == 0,
            "disabling playback flushes queued samples");
    voice.ConfigureAsync(buffer.data(), loopFrames, 0.0, loopFrames,
                         1.0f, 1.0f);
    voice.Reset(20000.0, 1.0f, 1.0f);
    Require(voice.AsyncQueuedSamples() == 0,
            "reset starts with an empty output queue");
    voice.SetAsyncEnabled(true);
    bool receivedResetPosition = false;
    for (std::size_t frame = 0; frame < 512 && !receivedResetPosition; ++frame)
    {
        voice.ProcessBackground();
        aurora::dsp::BungeeVoice::OutputSample output;
        if (voice.Pop(nullptr, 0, 0.0, 0.0, 1.0f, 1.0f, output))
        {
            Require(output.position > 20000.0
                        && output.position < 30000.0,
                    "reset resumes near its new loop position");
            receivedResetPosition = true;
        }
    }
    Require(receivedResetPosition,
            "background producer resumes after reset");
}
}

int main()
{
    TestBackgroundProducerFeedsAudioConsumer();
    return 0;
}
