#include "aurora/dsp/NativeVocoderVoice.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
using Voice = aurora::dsp::NativeVocoderVoice;
constexpr double pi = 3.14159265358979323846;

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

void TestTone(float speed, float pitch, double frequency)
{
    constexpr std::size_t count = 48000;
    std::vector<float> input(count);
    for (std::size_t i = 0; i < count; ++i)
        input[i] = 0.4f * std::sin(2.0 * pi * frequency * i / 48000);
    Voice voice;
    Require(voice.Initialize(48000), "native voice initializes");
    voice.Reset(12000.0, speed, pitch);
    double real = 0.0, imaginary = 0.0, energy = 0.0, error = 0.0;
    constexpr std::size_t frames = 24000;
    const std::size_t skip = 2 * static_cast<std::size_t>(aurora::dsp::KarmaTuning::fftSize);
    for (std::size_t i = 0; i < frames; ++i)
    {
        Voice::OutputSample output;
        Require(voice.Pop(input.data(), count, 0, count, speed, pitch, output),
                "native voice produces every sample");
        Require(std::isfinite(output.sample) && std::isfinite(output.position),
                "native output and position remain finite");
        double expectedPosition = std::fmod(12000.0 + speed * i, count);
        if (expectedPosition < 0.0)
            expectedPosition += count;
        Require(std::fabs(output.position - expectedPosition) < 0.001,
                "playhead follows speed inside the selected window");
        if (i < skip)
            continue;
        const double angle = 2.0 * pi * frequency * pitch * i / 48000;
        real += output.sample * std::cos(angle);
        imaginary += output.sample * std::sin(angle);
        energy += output.sample * output.sample;
        if (speed == 1.0f && pitch == 1.0f)
        {
            const double delta = output.sample - input[static_cast<std::size_t>(expectedPosition)];
            error += delta * delta;
        }

    }
    const double coherence = 2.0 * (real * real + imaginary * imaginary)
                           / ((frames - skip) * energy);
    std::printf("frequency %.0f speed %.2f pitch %.2f: energy %.5f coherence %.5f unity-error %.7f\n",
                frequency, speed, pitch, energy / (frames - skip), coherence,
                std::sqrt(error / energy));
    Require(energy / (frames - skip) > 0.01, "tone remains audible");
    Require(coherence > 0.75, "output has the requested pitch");
    if (speed == 1.0f && pitch == 1.0f)
        Require(std::sqrt(error / energy) < 0.01, "unity output matches source");
}

void TestUnityWindow(float speed)
{
    constexpr std::size_t region = 4096;
    constexpr std::size_t start = 3800;
    constexpr std::size_t length = 2048;
    std::vector<float> input(region);
    uint32_t random = 1234567;
    for (float& sample : input)
    {
        random = random * 1664525u + 1013904223u;
        sample = static_cast<float>(random >> 8) / 8388608.0f - 1.0f;
    }
    Voice voice;
    Require(voice.Initialize(48000), "native window voice initializes");
    voice.Reset(100, speed, 1.0f);
    double error = 0.0, energy = 0.0;
    for (std::size_t i = 0; i < length * 4; ++i)
    {
        Voice::OutputSample output;
        Require(voice.Pop(input.data(), region, start, length, speed, 1.0f, output),
                "native window outputs samples");
        const auto index = (start + static_cast<std::size_t>(output.position)) % region;
        const double difference = output.sample - input[index];
        error += difference * difference;
        energy += input[index] * input[index];
    }
    std::printf("window speed %.2f: error %.7f\n", speed, std::sqrt(error / energy));
    Require(std::sqrt(error / energy) < 0.01,
            "unity playback reconstructs noise through selected-window wraps");
}
}

int main()
{
#if defined(KARMA_NATIVE_TRANSIENT_RESET)
    aurora::dsp::KarmaTuning::transientPercent = 30;
#endif
    for (int fft : {512, 1024, 2048})
        for (int hop : {128, 256, 512})
        {
            if (!aurora::dsp::KarmaTuning::SetFft(fft, hop))
            {
                Require(fft / hop < 4, "only low-overlap FFT pairs are rejected");
                continue;
            }
            std::printf("fft %d hop %d\n", fft, hop);
            TestTone(1.0f, 1.0f, 375.0);
            TestTone(0.5f, 1.0f, 440.0);
            TestTone(1.0f, 1.5f, 440.0);
            TestTone(-1.0f, 1.0f, 440.0);
        }
    {
        using aurora::dsp::KarmaTuning;
        KarmaTuning::SetFft(1024, 256);
        for (int shape : {0, 1, 2})
            for (int interpolation : {0, 1})
            {
                KarmaTuning::windowShape = shape;
                KarmaTuning::interpolation = interpolation;
                std::printf("shape %d interpolation %d\n", shape, interpolation);
                TestTone(1.0f, 1.0f, 375.0);
                TestTone(0.5f, 1.0f, 440.0);
                TestTone(1.0f, 1.5f, 440.0);
                TestTone(-1.0f, 1.0f, 440.0);
            }
        KarmaTuning::windowShape = 0;
        KarmaTuning::interpolation = 1;
        for (float floorDb : {-60.0f, -30.0f, -10.0f})
        {
            KarmaTuning::quietBinFloorDb = floorDb;
            std::printf("quiet bin floor %.0f dB\n", floorDb);
            TestTone(1.0f, 1.0f, 375.0);
            TestTone(0.5f, 1.0f, 440.0);
            TestTone(1.0f, 1.5f, 440.0);
        }
        KarmaTuning::quietBinFloorDb = -120.0f;
        KarmaTuning::interpolation = 1;
    }
    Require(!aurora::dsp::KarmaTuning::SetFft(1000, 256), "non-power-of-two FFT is rejected");
    aurora::dsp::KarmaTuning::SetFft(1024, 256);
    TestTone(1.0f, 1.0f, 375.0);
    TestTone(0.5f, 1.0f, 75.0);
    TestTone(1.5f, 1.0f, 75.0);
    TestTone(0.5f, 1.0f, 375.0);
    TestTone(1.0f, 1.5f, 375.0);
    TestTone(-1.0f, 1.0f, 375.0);
    TestTone(0.0f, 1.0f, 375.0);
    TestTone(0.5f, 1.0f, 440.0);
    TestTone(1.0f, 1.5f, 440.0);
    TestTone(-1.0f, 1.0f, 440.0);
    TestTone(0.0f, 1.0f, 440.0);
    TestTone(2.0f, 0.5f, 440.0);
    TestTone(-2.0f, 2.0f, 440.0);
    TestTone(1.0f, 2.0f, 440.0);
    TestUnityWindow(1.0f);
    TestUnityWindow(-1.0f);
    return 0;
}
