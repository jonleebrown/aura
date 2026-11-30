#include "aurora/dsp/NativeStft.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
using Stft = aurora::dsp::NativeStft;

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

void TestReconstruction(float dc, float nyquist, float frequency)
{
    constexpr std::size_t count = 8192;
    std::array<float, count + Stft::fftSize> input{};
    std::array<float, Stft::hopSize> output{};
    for (std::size_t i = 0; i < input.size(); ++i)
        input[i] = dc + ((i & 1) ? -nyquist : nyquist)
                 + 0.25f * std::sin(frequency * i);

    Stft stft;
    Require(stft.Initialize(), "CMSIS FFT initialization succeeds");
    float maxError = 0.0f;
    for (std::size_t position = 0; position < count; position += Stft::hopSize)
    {
        stft.Analyze(input.data() + position);
        stft.Synthesize(output.data());
        if (position >= Stft::fftSize - Stft::hopSize)
            for (std::size_t i = 0; i < output.size(); ++i)
                maxError = std::fmax(maxError,
                                     std::fabs(output[i] - input[position + i]));
    }
    if (maxError > 0.00001f)
    {
        std::fprintf(stderr, "Reconstruction maximum error: %.9g\n", maxError);
        Require(false, "overlap-add reconstructs the input after startup");
    }
    stft.Reset();
    std::array<float, Stft::fftSize> silence{};
    stft.Analyze(silence.data());
    stft.Synthesize(output.data());
    for (float sample : output)
        Require(sample == 0.0f, "reset clears the overlap tail");
}

void TestStereoIsolation()
{
    Stft left, right, reference;
    Require(left.Initialize() && right.Initialize() && reference.Initialize(),
            "stereo FFT initialization succeeds");
    std::array<float, Stft::fftSize> leftInput{}, rightInput{};
    std::array<float, Stft::hopSize> leftOutput{}, rightOutput{}, expected{};
    for (std::size_t grain = 0; grain < 24; ++grain)
    {
        for (std::size_t i = 0; i < Stft::fftSize; ++i)
        {
            const auto position = grain * Stft::hopSize + i;
            leftInput[i] = 0.2f * std::sin(position * 0.07f);
            rightInput[i] = 0.3f * std::cos(position * 0.11f);
        }
        left.Analyze(leftInput.data());
        right.Analyze(rightInput.data());
        reference.Analyze(leftInput.data());
        left.Synthesize(leftOutput.data());
        right.Synthesize(rightOutput.data());
        reference.Synthesize(expected.data());
        for (std::size_t i = 0; i < Stft::hopSize; ++i)
        {
            Require(leftOutput[i] == expected[i], "channels have independent state");
            Require(std::isfinite(rightOutput[i]), "right channel remains finite");
        }
    }
}
}

int main()
{
    TestReconstruction(0.3f, 0.0f, 0.0f);
    TestReconstruction(0.0f, 0.3f, 0.0f);
    TestReconstruction(-0.15f, 0.1f, 0.037f);
    TestReconstruction(0.05f, -0.07f, 0.49f);
    TestStereoIsolation();
    for (int shape : {1, 2})
    {
        aurora::dsp::KarmaTuning::windowShape = shape;
        TestReconstruction(0.3f, 0.0f, 0.0f);
        TestReconstruction(-0.15f, 0.1f, 0.037f);
    }
    aurora::dsp::KarmaTuning::windowShape = 0;
    return 0;
}
