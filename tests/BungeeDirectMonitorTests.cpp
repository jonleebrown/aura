#include "aurora/dsp/StereoLooper.h"

#include <array>
#include <cmath>
#include <cstdio>

int main()
{
    constexpr std::size_t capacity = 128;
    std::array<float, capacity> left{};
    std::array<float, capacity> right{};
    aurora::dsp::StereoLooper looper;
    if (!looper.Initialize(left.data(), right.data(), capacity, capacity))
        return 1;
    for (std::size_t i = 0; i < capacity; ++i)
        left[i] = static_cast<float>(i + 1) / 256.0f;

    aurora::dsp::StereoLooper::ChannelParameters parameters;
    parameters.inputLevel = 1.0f;
    parameters.loopLevel = 1.0f;
    parameters.record = true;
    parameters.recordFromStart = true;
    std::array<float, 32> silence{};
    std::array<float, 32> outLeft{};
    std::array<float, 32> outRight{};
    looper.ProcessBlock(silence.data(), silence.data(),
                        outLeft.data(), outRight.data(), silence.size(),
                        parameters, parameters);
    for (std::size_t i = 0; i < outLeft.size(); ++i)
    {
        const float expected = static_cast<float>(i + 1) / 512.0f;
        if (std::fabs(outLeft[i] - expected) > 0.00001f)
        {
            std::fprintf(stderr, "monitor sample %zu: got %f, expected %f\n",
                         i, outLeft[i], expected);
            return 1;
        }
    }
    return 0;
}
