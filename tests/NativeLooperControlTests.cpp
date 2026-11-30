#include "aurora/dsp/KarmaControlState.h"
#include "aurora/dsp/StereoLooper.h"

#include <algorithm>
#include <array>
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

void TestStartSelection(aurora::dsp::StereoLooper::WindowUpdateMode mode)
{
    constexpr std::size_t frames = 32768;
    constexpr std::size_t block = 256;
    using Looper = aurora::dsp::StereoLooper;
    std::vector<float> left(frames), right(frames);
    Looper looper;
    Require(looper.Initialize(left.data(), right.data(), frames, frames),
            "start selection looper initializes");
    for (std::size_t i = 0; i < frames; ++i)
        left[i] = right[i] = i < frames / 2 ? 0.2f : -0.3f;
    Looper::ChannelParameters p;
    p.inputLevel = 0.0f;
    p.loopLevel = 1.0f;
    p.length = 0.125f;
    p.windowUpdateMode = mode;
    std::array<float, block> input{}, outputL{}, outputR{};
    const auto render = [&](int blocks)
    {
        double mean = 0.0;
        for (int i = 0; i < blocks; ++i)
        {
            looper.ProcessBlock(input.data(), input.data(), outputL.data(),
                                outputR.data(), block, p, p);
            if (i >= blocks - 8)
                for (std::size_t j = 0; j < block; ++j)
                {
                    Require(std::isfinite(outputL[j]) && std::isfinite(outputR[j]),
                            "window changes remain finite");
                    mean += outputL[j];
                }
        }
        return mean / (8 * block);
    };
    const double first = render(40);
    p.start = 0.625f;
    const double second = render(40);
    p.start = 0.125f;
    const double back = render(40);
    std::printf("start mode %s means %.4f %.4f %.4f\n",
                mode == Looper::WindowUpdateMode::Smooth ? "smooth" : "jump",
                first, second, back);
    Require(std::fabs(first - 0.1) < 0.01
                && std::fabs(second + 0.15) < 0.01
                && std::fabs(back - 0.1) < 0.01,
            "short loop follows start selection in both directions");
}

void TestJumpMovementKeepsPlaying()
{
    using Looper = aurora::dsp::StereoLooper;
    constexpr std::size_t frames = 32768, block = 256;
    std::vector<float> left(frames), right(frames);
    Looper looper;
    Require(looper.Initialize(left.data(), right.data(), frames, frames),
            "jump movement looper initializes");
    std::fill(left.begin(), left.end(), 0.4f);
    std::fill(right.begin(), right.end(), -0.3f);
    Looper::ChannelParameters p;
    p.inputLevel = 0.0f;
    p.loopLevel = 1.0f;
    p.length = 0.25f;
    p.windowUpdateMode = Looper::WindowUpdateMode::Jump;
    std::array<float, block> input{}, outputL{}, outputR{};
    for (int i = 0; i < 16; ++i)
        looper.ProcessBlock(input.data(), input.data(), outputL.data(),
                            outputR.data(), block, p, p);
    float minLeft = 1.0f, minRight = 1.0f;
    for (int b = 0; b < 80; ++b)
    {
        p.start = static_cast<float>(b) / 100.0f;
        looper.ProcessBlock(input.data(), input.data(), outputL.data(),
                            outputR.data(), block, p, p);
        for (std::size_t i = 0; i < block; ++i)
        {
            minLeft = std::fmin(minLeft, outputL[i]);
            minRight = std::fmin(minRight, -outputR[i]);
        }
    }
    std::printf("jump movement minimum L %.5f R %.5f\n", minLeft, minRight);
    Require(minLeft > 0.18f && minRight > 0.13f,
            "moving Start in jump mode keeps both channels playing");
}

void TestUnityPlaybackIsDirect()
{
    constexpr std::size_t frames = 8192;
    constexpr std::size_t block = 256;
    using Looper = aurora::dsp::StereoLooper;
    std::vector<float> left(frames), right(frames);
    Looper looper;
    Require(looper.Initialize(left.data(), right.data(), frames, frames),
            "unity bypass looper initializes");
    for (std::size_t i = 0; i < frames; ++i)
        left[i] = right[i] = 0.4f * std::sin(0.05f * static_cast<float>(i))
                           + 0.2f * std::sin(0.31f * static_cast<float>(i));
    Looper::ChannelParameters p;
    p.inputLevel = 0.0f;
    p.loopLevel = 1.0f;
    p.length = 1.0f;
    std::array<float, block> input{}, outputL{}, outputR{};
    std::vector<float> played;
    for (int pass = 0; pass < 4; ++pass)
        for (std::size_t b = 0; b < frames / block; ++b)
        {
            looper.ProcessBlock(input.data(), input.data(), outputL.data(),
                                outputR.data(), block, p, p);
            played.insert(played.end(), outputL.begin(), outputL.end());
        }
    // The stereo output mix halves a mono loop.
    double worst = 0.0;
    for (std::size_t i = 0; i < played.size(); ++i)
        worst = std::fmax(worst, std::fabs(played[i] - 0.5f * left[i % frames]));
    std::printf("unity direct playback worst error %.6f\n", worst);
    Require(worst < 1.0e-4, "exact unity playback repeats the loop without vocoder error");

    p.speed = 1.25f;
    for (int i = 0; i < 80; ++i)
    {
        looper.ProcessBlock(input.data(), input.data(), outputL.data(),
                            outputR.data(), block, p, p);
        for (std::size_t j = 0; j < block; ++j)
            Require(std::isfinite(outputL[j]), "leaving unity stays finite");
    }
}

void TestWindowKnobNoiseIsIgnored()
{
    constexpr std::size_t frames = 48000;
    constexpr std::size_t block = 256;
    using Looper = aurora::dsp::StereoLooper;
    const auto run = [&](float noise)
    {
        std::vector<float> left(frames), right(frames);
        Looper looper;
        Require(looper.Initialize(left.data(), right.data(), frames, frames),
                "window noise looper initializes");
        for (std::size_t i = 0; i < frames; ++i)
            left[i] = right[i] = 0.3f * std::sin(0.0290f * static_cast<float>(i))
                               + 0.15f * std::sin(0.0580f * static_cast<float>(i));
        Looper::ChannelParameters p;
        p.inputLevel = 0.0f;
        p.loopLevel = 1.0f;
        p.length = 1.0f;
        p.speed = 1.25f;
        std::array<float, block> input{}, outputL{}, outputR{};
        std::vector<float> played;
        unsigned seed = 7;
        for (int b = 0; b < 750; ++b)
        {
            seed = seed * 1664525U + 1013904223U;
            const float jitter = b == 0 ? 0.0f
                               : (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f)
                                     * noise;
            auto q = p;
            q.start = std::fmax(0.0f, jitter);
            q.length = 1.0f - std::fabs(jitter);
            q.regionLength = 1.0f;
            looper.ProcessBlock(input.data(), input.data(), outputL.data(),
                                outputR.data(), block, q, q);
            played.insert(played.end(), outputL.begin(), outputL.end());
        }
        return played;
    };
    const auto clean = run(0.0f);
    const auto noisy = run(0.0003f);
    double difference = 0.0, energy = 0.0;
    for (std::size_t i = clean.size() / 2; i < clean.size(); ++i)
    {
        const double d = clean[i] - noisy[i];
        difference += d * d;
        energy += static_cast<double>(clean[i]) * clean[i];
    }
    std::printf("window knob noise relative error %.6f\n",
                std::sqrt(difference / (energy + 1.0e-30)));
    Require(difference < 1.0e-6 * energy,
            "tiny Start/Length control noise does not disturb playback");
}

void TestPitchDetent()
{
    using Controls = aurora::dsp::KarmaControlState;
    bool exact = true;
    for (float control = 0.481f; control <= 0.519f; control += 0.005f)
        exact = exact && Controls::MapPitchRatio(control) == 1.0f;
    Require(exact, "noon pitch dead zone is exactly unison");
    Require(std::fabs(Controls::MapPitchRatio(0.0f) - 0.25f) < 1.0e-5f
                && std::fabs(Controls::MapPitchRatio(1.0f) - 4.0f) < 1.0e-5f,
            "pitch endpoints span two octaves each way");
    Require(Controls::MapPitchRatio(0.53f) > 1.0f
                && Controls::MapPitchRatio(0.47f) < 1.0f
                && Controls::MapPitchRatio(0.521f) < 1.01f,
            "pitch leaves the dead zone continuously");
}

    void TestPartialErase()
    {
        constexpr std::size_t frames = 4096;
        using Looper = aurora::dsp::StereoLooper;
        std::vector<float> left(frames), right(frames);
        Looper looper;
        Require(looper.Initialize(left.data(), right.data(), frames, frames),
                "partial erase looper initializes");
        std::fill(left.begin(), left.end(), 0.4f);
        std::fill(right.begin(), right.end(), -0.3f);
        Looper::ChannelParameters l, r;
        l.inputLevel = r.inputLevel = 0.0f;
        l.loopLevel = r.loopLevel = 1.0f;
        l.speed = 2.0f;
        l.erase = true;
        std::array<float, 256> input{}, outputL{}, outputR{};
        looper.ProcessBlock(input.data(), input.data(), outputL.data(), outputR.data(),
                            256, l, r);
        Require(std::count(left.begin(), left.end(), 0.0f) == 512,
                "momentary erase clears the traversed interval only");
        Require(std::all_of(right.begin(), right.end(),
                            [](float sample) { return sample == -0.3f; }),
                "momentary erase does not alter the unselected channel");
    }
    void TestEraseCoversLoop(float speed)
    {
        constexpr std::size_t frames = 4096;
        constexpr std::size_t block = 256;
        using Looper = aurora::dsp::StereoLooper;
        std::vector<float> left(frames), right(frames);
        Looper looper;
        Require(looper.Initialize(left.data(), right.data(), frames, frames),
                "erase coverage looper initializes");
        std::fill(left.begin(), left.end(), 0.4f);
        std::fill(right.begin(), right.end(), -0.3f);
        Looper::ChannelParameters p;
        p.inputLevel = 0.0f;
        p.loopLevel = 1.0f;
        p.speed = speed;
        p.erase = true;
        std::array<float, block> input{}, outputL{}, outputR{};
        const std::size_t eraseFrames = static_cast<std::size_t>(
            std::ceil(frames / std::fabs(speed))) + 1;
        for (std::size_t i = 0; i < eraseFrames; i += block)
        {
            const auto count = std::min(block, eraseFrames - i);
            looper.ProcessBlock(input.data(), input.data(), outputL.data(), outputR.data(),
                                count, p, p);
        }
        const auto remaining = std::count_if(left.begin(), left.end(),
                                             [](float sample) { return sample != 0.0f; });
        std::printf("erase speed %.2f: %zu samples remain\n", speed,
                    static_cast<std::size_t>(remaining));
        Require(remaining == 0
                    && std::all_of(right.begin(), right.end(),
                                   [](float sample) { return sample == 0.0f; }),
                "a full erase traversal clears every stereo sample");
        p.erase = false;
        for (std::size_t i = 0; i < 2 * frames / block; ++i)
        {
            looper.ProcessBlock(input.data(), input.data(), outputL.data(), outputR.data(),
                                block, p, p);
            for (std::size_t j = 0; j < block; ++j)
                Require(outputL[j] == 0.0f && outputR[j] == 0.0f,
                        "erased loop remains silent after release");
    }
    }
}

int main()
{
    constexpr std::size_t frames = 4096;
    constexpr std::size_t block = 256;
    using Looper = aurora::dsp::StereoLooper;
    using Parameters = Looper::ChannelParameters;
    std::vector<float> left(frames), right(frames);
    Looper looper;
    Require(looper.Initialize(left.data(), right.data(), frames, frames),
            "native stereo looper initializes");
    Parameters l, r;
    l.inputLevel = 0.5f;
    r.inputLevel = 1.0f;
    l.loopLevel = r.loopLevel = 0.0f;
    l.record = r.record = true;
    l.recordFromStart = r.recordFromStart = true;
    std::array<float, block> inputL{}, inputR{}, outL{}, outR{};
    inputL.fill(0.4f);
    inputR.fill(-0.3f);
    for (std::size_t i = 0; i < frames / block; ++i)
        looper.ProcessBlock(inputL.data(), inputR.data(), outL.data(), outR.data(),
                            block, l, r);
    Require(std::fabs(left[100] - 0.2f) < 1e-6f
                && std::fabs(right[100] + 0.3f) < 1e-6f,
            "recording keeps separate inputs and input levels");
    Require(std::fabs(outL[0] - 0.1f) < 1e-6f
                && std::fabs(outR[0] + 0.15f) < 1e-6f,
            "input monitoring retains output headroom");

    l.record = r.record = false;
    l.recordFromStart = r.recordFromStart = false;
    l.loopLevel = r.loopLevel = 1.0f;
    l.inputLevel = r.inputLevel = 0.0f;
    for (int i = 0; i < 12; ++i)
        looper.ProcessBlock(inputL.data(), inputR.data(), outL.data(), outR.data(),
                            block, l, r);
    Require(std::fabs(outL[block - 1] - 0.1f) < 0.01f
                && std::fabs(outR[block - 1] + 0.15f) < 0.01f,
            "loop levels independently return captured stereo audio");

    const auto rightBefore = right;
    l.record = true;
    l.inputLevel = 1.0f;
    inputL.fill(0.7f);
    looper.ProcessBlock(inputL.data(), inputR.data(), outL.data(), outR.data(),
                        block, l, r);
    Require(std::count_if(left.begin(), left.end(),
                          [](float x) { return std::fabs(x - 0.7f) < 1e-6f; })
                == block && right == rightBefore,
            "left overdub replaces left samples without changing right");

    l.record = false;
    l.erase = true;
    l.speed = 0.0f;
    looper.ProcessBlock(inputL.data(), inputR.data(), outL.data(), outR.data(),
                        block, l, r);
    Require(std::count(left.begin(), left.end(), 0.0f) >= 1 && right == rightBefore,
            "left erase clears under the head without changing right");
    TestEraseCoversLoop(1.01f);
    TestEraseCoversLoop(-1.01f);
    TestEraseCoversLoop(2.0f);
    TestEraseCoversLoop(-2.0f);
    TestEraseCoversLoop(0.75f);
    TestPartialErase();
    TestStartSelection(Looper::WindowUpdateMode::Smooth);
    TestStartSelection(Looper::WindowUpdateMode::Jump);
    TestJumpMovementKeepsPlaying();
    TestPitchDetent();
    TestUnityPlaybackIsDirect();
    TestWindowKnobNoiseIsIgnored();
    return 0;
}
