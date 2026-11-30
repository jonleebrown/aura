#include "aurora/dsp/NativeVocoderVoice.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

void TestImpulse(float speed, int offset)
{
    constexpr std::size_t sampleRate = 48000;
    std::vector<float> input(sampleRate);
    input[12000 + offset] = 1.0f;
    aurora::dsp::NativeVocoderVoice voice;
    Require(voice.Initialize(sampleRate), "transient voice initializes");
    const double start = speed < 0.0f ? 24000.0 : 0.0;
    voice.Reset(start, speed, 1.0f);
    float peak = 0.0f;
    double energy = 0.0;
    for (std::size_t i = 0; i < sampleRate; ++i)
    {
        aurora::dsp::NativeVocoderVoice::OutputSample output;
        Require(voice.Pop(input.data(), input.size(), 0, input.size(), speed,
                          1.0f, output),
                "transient playback produces output");
        Require(std::isfinite(output.sample), "transient output remains finite");
        peak = std::fmax(peak, std::fabs(output.sample));
        energy += output.sample * output.sample;
    }
    std::printf("impulse speed %.2f offset %d peak %.6f energy %.6f\n",
                speed, offset, peak, energy);
    Require(peak >= 0.39f, "transient retains a measurable impulse peak");
    Require(energy < 4.0, "transient energy remains bounded");
}

#if defined(KARMA_NATIVE_TRANSIENT_ADAPTIVE)
void TestQuietRepeatedAttacks(float speed, bool withTone)
{
    constexpr std::size_t sampleRate = 48000;
    constexpr float quietGain = 1.0f / 8192.0f;
    std::vector<float> input(sampleRate), quiet(sampleRate);
    if (withTone)
        for (std::size_t i = 0; i < sampleRate; ++i)
            input[i] = 0.1f * std::sin(0.028f * static_cast<float>(i));
    for (std::size_t i = 9000; i < 34000; i += 1103)
        input[i] += 0.5f;
    for (std::size_t i = 0; i < sampleRate; ++i)
        quiet[i] = input[i] * quietGain;

    aurora::dsp::NativeVocoderVoice loudVoice, quietVoice;
    Require(loudVoice.Initialize(sampleRate) && quietVoice.Initialize(sampleRate),
            "adaptive transient voices initialize");
    const double start = speed < 0.0f ? 40000.0 : 0.0;
    loudVoice.Reset(start, speed, 1.0f);
    quietVoice.Reset(start, speed, 1.0f);
    double error = 0.0, energy = 0.0;
    for (std::size_t i = 0; i < sampleRate; ++i)
    {
        aurora::dsp::NativeVocoderVoice::OutputSample loud, soft;
        Require(loudVoice.Pop(input.data(), sampleRate, 0, sampleRate, speed, 1.0f, loud)
                    && quietVoice.Pop(quiet.data(), sampleRate, 0, sampleRate,
                                      speed, 1.0f, soft),
                "repeated attack voices produce samples");
        Require(std::isfinite(loud.sample) && std::isfinite(soft.sample),
                "repeated attack output is finite");
        const double difference = loud.sample - soft.sample / quietGain;
        error += difference * difference;
        energy += loud.sample * loud.sample;
    }
    const double normalizedError = std::sqrt(error / energy);
    std::printf("quiet repeated attacks speed %.2f tone %d normalized error %.7f\n",
                speed, withTone, normalizedError);
    Require(energy > 0.1 && normalizedError < 0.005,
            "quiet and loud attacks use equivalent transient processing");
}
#endif

std::vector<float> RenderAttacks(int percent)
{
    constexpr std::size_t sampleRate = 48000;
    std::vector<float> input(sampleRate);
    for (std::size_t i = 0; i < sampleRate; ++i)
        input[i] = 0.1f * std::sin(0.028f * static_cast<float>(i));
    for (std::size_t i = 9000; i < 34000; i += 1103)
        input[i] += 0.5f;
    aurora::dsp::KarmaTuning::transientPercent = percent;
    aurora::dsp::NativeVocoderVoice voice;
    Require(voice.Initialize(sampleRate), "level voice initializes");
    voice.Reset(0.0, 0.75f, 1.0f);
    std::vector<float> output(sampleRate);
    for (float& sample : output)
    {
        aurora::dsp::NativeVocoderVoice::OutputSample result;
        Require(voice.Pop(input.data(), sampleRate, 0, sampleRate, 0.75f, 1.0f,
                          result),
                "level voice produces output");
        sample = result.sample;
    }
    return output;
}

double Difference(const std::vector<float>& a, const std::vector<float>& b)
{
    double sum = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
        sum += (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt(sum);
}

void TestTransientPercent()
{
    using aurora::dsp::KarmaTuning;
    const auto off = RenderAttacks(0);
    const double moderate = Difference(off, RenderAttacks(50));
    const double full = Difference(off, RenderAttacks(100));
    std::printf("transient percent change 50: %.4f 100: %.4f\n", moderate, full);
    Require(moderate > 0.01, "50 percent changes the output");
    Require(full > 0.01, "100 percent changes the output");
    KarmaTuning::transientPercent = 0;
}

void TestPeakLockingAndCurve()
{
    using aurora::dsp::KarmaTuning;
    const auto locked = RenderAttacks(0);
    KarmaTuning::peakLocking = 0;
    const auto unlocked = RenderAttacks(0);
    KarmaTuning::peakLocking = 1;
    std::printf("peak locking off change: %.4f\n", Difference(locked, unlocked));
    Require(Difference(locked, unlocked) > 0.01, "peak locking setting changes the output");

    KarmaTuning::transientTriggerCurve = 1.0f;
    Require(KarmaTuning::TransientThreshold(50) > 0.14f
                && KarmaTuning::TransientThreshold(50) < 0.16f,
            "curve 1 halves the trigger at 50 percent");
    KarmaTuning::transientTriggerCurve = 2.0f;
    Require(KarmaTuning::TransientThreshold(100) == 0.0f, "100 percent has no threshold");
    Require(KarmaTuning::TransientDecay(256) > 0.98f
                && KarmaTuning::TransientDecay(256) < 0.995f,
            "default memory decays about 1 percent per grain");
}
}

int main()
{
    TestTransientPercent();
    TestPeakLockingAndCurve();
    // About the earlier fixed 15% trigger.
    aurora::dsp::KarmaTuning::transientPercent = 30;
    for (float speed : {0.5f, 0.75f, 1.5f, -0.5f, -1.5f})
        for (int offset : {0, 64, 128, 192, 255})
            TestImpulse(speed, offset);
#if defined(KARMA_NATIVE_TRANSIENT_ADAPTIVE)
    for (bool withTone : {false, true})
    {
        TestQuietRepeatedAttacks(0.5f, withTone);
        TestQuietRepeatedAttacks(1.5f, withTone);
        TestQuietRepeatedAttacks(-0.75f, withTone);
    }
#endif
    return 0;
}
