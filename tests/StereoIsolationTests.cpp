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

void Test(float speed, float pitch)
{
    constexpr std::size_t frames = 48000;
    constexpr std::size_t block = 256;
    using Looper = aurora::dsp::StereoLooper;
    using Parameters = Looper::ChannelParameters;
    std::vector<float> sl(frames), sr(frames), ll(frames), lr(frames),
                       rl(frames), rr(frames);
    Looper stereo, leftOnly, rightOnly;
    Require(stereo.Initialize(sl.data(), sr.data(), frames, 0), "stereo init");
    Require(leftOnly.Initialize(ll.data(), lr.data(), frames, 0), "left init");
    Require(rightOnly.Initialize(rl.data(), rr.data(), frames, 0), "right init");
    Parameters active, inactive;
    active.inputLevel = 1.0f;
    active.loopLevel = 0.0f;
    active.record = true;
    active.recordFromStart = true;
    inactive.inputLevel = 0.0f;
    inactive.loopLevel = 0.0f;
    std::array<float, block> inputL{}, inputR{}, outSL{}, outSR{},
                             outLL{}, outLR{}, outRL{}, outRR{};
    for (std::size_t base = 0; base < frames; base += block)
    {
        const auto count = std::min(block, frames - base);
        for (std::size_t i = 0; i < count; ++i)
        {
            inputL[i] = 0.3f * std::sin((base + i) * 0.031f);
            inputR[i] = 0.2f * std::cos((base + i) * 0.052f);
        }
        stereo.ProcessBlock(inputL.data(), inputR.data(), outSL.data(), outSR.data(), count, active, active);
        leftOnly.ProcessBlock(inputL.data(), inputR.data(), outLL.data(), outLR.data(), count, active, inactive);
        rightOnly.ProcessBlock(inputL.data(), inputR.data(), outRL.data(), outRR.data(), count, inactive, active);
    }
    Require(sl == ll && sr == rr, "stereo captures match independent recordings");
    inputL.fill(0.0f);
    inputR.fill(0.0f);
    active.record = false;
    active.recordFromStart = false;
    active.finishRecordAtFullWindow = true;
    active.inputLevel = 0.0f;
    active.loopLevel = 1.0f;
    active.speed = speed;
    active.pitch = pitch;
    double leftEnergy = 0.0;
    double rightEnergy = 0.0;
    for (std::size_t base = 0; base < 3 * frames; base += block)
    {
        const auto count = std::min(block, 3 * frames - base);
        stereo.ProcessBlock(inputL.data(), inputR.data(), outSL.data(), outSR.data(), count, active, active);
        leftOnly.ProcessBlock(inputL.data(), inputR.data(), outLL.data(), outLR.data(), count, active, inactive);
        rightOnly.ProcessBlock(inputL.data(), inputR.data(), outRL.data(), outRR.data(), count, inactive, active);
        active.finishRecordAtFullWindow = false;
        for (std::size_t i = 0; i < count; ++i)
        {
            Require(std::isfinite(outSL[i]) && std::isfinite(outSR[i])
                        && outSL[i] == outLL[i] && outSR[i] == outRR[i],
                    "stereo output matches independent per-channel processing");
            leftEnergy += outSL[i] * outSL[i];
            rightEnergy += outSR[i] * outSR[i];
        }
    }
    Require(leftEnergy > 1.0 && rightEnergy > 1.0,
            "both channels produce sustained audio");
}
}

int main()
{
    Test(1.0f, 1.0f);
    Test(0.75f, 1.5f);
    Test(-1.0f, 0.75f);
    return 0;
}
