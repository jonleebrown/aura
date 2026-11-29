#include "aurora/dsp/BungeeVoice.h"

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
}

int main(int argc, char** argv)
{
    Require(argc == 2, "provide output file path");
    FILE* file = std::fopen(argv[1], "wb");
    Require(file != nullptr, "open output");
    constexpr int frames = 22051;
    std::vector<float> left(frames), right(frames);
    for (int i = 0; i < frames; ++i)
    {
        left[i] = 0.3f * std::sin(i * 0.037f) + 0.1f * std::sin(i * 0.193f);
        right[i] = 0.2f * std::cos(i * 0.053f) + 0.07f * std::sin(i * 0.17f);
    }
    struct Scenario { double start, length; float speed, pitch; };
    const Scenario scenarios[] = {
        {0.0, 17000.0, 1.0f, 1.0f},
        {4000.0, 19000.0, 0.75f, 1.5f},
        {8000.0, 13000.0, -0.75f, 0.75f},
        {0.25, 17000.5, 1.0f, 1.5f},
        {18000.75, 12000.25, -0.5f, 1.25f},
        {17000.5, 13.75, 1.0f, 0.75f},
    };
    for (const auto& scenario : scenarios)
    {
        aurora::dsp::BungeeVoice voices[2];
        for (auto& voice : voices)
        {
            Require(voice.Initialize(48000), "initialize voice");
            voice.Reset(0.0, scenario.speed, scenario.pitch);
        }
        std::size_t valid = 0;
        for (int i = 0; i < 48000; ++i)
        {
            for (int channel = 0; channel < 2; ++channel)
            {
                aurora::dsp::BungeeVoice::OutputSample output;
                const bool produced = voices[channel].Pop(
                    channel == 0 ? left.data() : right.data(), frames,
                    scenario.start, scenario.length, scenario.speed,
                    scenario.pitch, output);
                const float values[] = {produced ? 1.0f : 0.0f,
                                        output.sample,
                                        static_cast<float>(output.position)};
                Require(std::isfinite(values[1]) && std::isfinite(values[2]),
                        "output is finite");
                Require(std::fwrite(values, sizeof(float), 3, file) == 3,
                        "write output");
                valid += produced;
            }
        }
        Require(valid > 80000, "stereo voices produce sustained playback");
    }
    Require(std::fclose(file) == 0, "close output");
    return 0;
}
