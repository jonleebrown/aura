#include "aurora/dsp/StereoLooper.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
constexpr std::size_t sampleRate = 48000;
constexpr std::size_t capacity = 40 * sampleRate;
constexpr std::size_t blockSize = 256;
constexpr std::size_t recordedFrames = 563 * blockSize;
#if defined(KARMA_TEST_MULTIPLE_PASSES)
constexpr std::size_t playbackFrames = 3 * recordedFrames;
#else
constexpr std::size_t playbackFrames = recordedFrames + sampleRate / 2;
#endif
constexpr double pi = 3.14159265358979323846;

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

float Melody(std::size_t frame, int take)
{
    const double frequencies[] = {220.0, 330.0, 392.0, 293.665};
    constexpr std::size_t noteFrames = sampleRate / 2;
    const std::size_t note = frame / noteFrames;
    const std::size_t within = frame % noteFrames;
    const double envelope = std::min({1.0, within / 480.0,
                                      (noteFrames - within) / 960.0});
    const double phase = 2.0 * pi * frequencies[(note + take) % 4]
                       * static_cast<double>(within) / sampleRate;
    return static_cast<float>(envelope * (0.32 * std::sin(phase)
                                         + 0.08 * std::sin(2.0 * phase)));
}

void RenderTake(aurora::dsp::StereoLooper& looper, std::vector<float>& left,
                int take, FILE* output)
{
    std::array<float, blockSize> input{}, silence{}, outLeft{}, outRight{};
    aurora::dsp::StereoLooper::ChannelParameters p, right;
    p.inputLevel = 1.0f;
    p.loopLevel = 0.0f;
    p.record = true;
    p.recordFromStart = true;
    for (std::size_t base = 0; base < recordedFrames; base += blockSize)
    {
        for (std::size_t i = 0; i < blockSize; ++i)
            input[i] = Melody(base + i, take);
        looper.ProcessBlock(input.data(), silence.data(), outLeft.data(),
                            outRight.data(), blockSize, p, right);
    }
    for (std::size_t i = 0; i < recordedFrames; ++i)
        Require(std::fabs(left[i] - Melody(i, take)) < 0.000001f,
                "recording must preserve each input sample");

    p.record = false;
    p.recordFromStart = false;
    p.finishRecordAtFullWindow = true;
    p.length = p.regionLength = static_cast<float>(recordedFrames) / capacity;
    p.inputLevel = 0.0f;
    p.loopLevel = 1.0f;
    std::vector<float> rendered;
    rendered.reserve(playbackFrames);
    for (std::size_t base = 0; base < playbackFrames; base += blockSize)
    {
        const auto count = std::min(blockSize, playbackFrames - base);
        looper.ProcessBlock(silence.data(), silence.data(), outLeft.data(),
                            outRight.data(), count, p, right);
        p.finishRecordAtFullWindow = false;
        for (std::size_t i = 0; i < count; ++i)
        {
            Require(std::isfinite(outLeft[i]), "playback must remain finite");
            rendered.push_back(outLeft[i]);
        }
    }
    Require(std::fwrite(rendered.data(), sizeof(float), rendered.size(), output)
                == rendered.size(), "write playback output");
    Require(std::fwrite(left.data(), sizeof(float), recordedFrames, output)
                == recordedFrames, "write captured source");
}
}

int main(int argc, char** argv)
{
    Require(argc == 2, "provide output file path");
    FILE* output = std::fopen(argv[1], "wb");
    Require(output != nullptr, "open playback output");
    std::vector<float> left(capacity), right(capacity);
    aurora::dsp::StereoLooper looper;
    Require(looper.Initialize(left.data(), right.data(), capacity, 0),
            "initialize looper");
    RenderTake(looper, left, 0, output);
#if !defined(KARMA_TEST_MULTIPLE_PASSES)
    looper.Clear();
    RenderTake(looper, left, 1, output);
#endif
    Require(std::fclose(output) == 0, "close playback output");
    return 0;
}
