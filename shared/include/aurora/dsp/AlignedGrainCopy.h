#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace aurora::dsp
{
inline bool CopyAlignedGrain(const float* source, std::size_t regionFrames,
                             double windowStart, double windowFrames,
                             int grainBegin, int count, float* destination)
{
    constexpr double limit = static_cast<double>(std::numeric_limits<int32_t>::max());
    if (regionFrames == 0 || regionFrames > static_cast<std::size_t>(limit)
        || !std::isfinite(windowStart) || !std::isfinite(windowFrames)
        || windowStart < 0.0 || windowStart > limit
        || windowFrames < 1.0 || windowFrames > limit
        || std::floor(windowStart) != windowStart
        || std::floor(windowFrames) != windowFrames || count < 0)
        return false;

    const auto length = static_cast<int64_t>(windowFrames);
    const auto region = static_cast<int64_t>(regionFrames);
    const auto start = static_cast<int64_t>(windowStart);
    int64_t position = static_cast<int64_t>(grainBegin) % length;
    if (position < 0)
        position += length;
    int64_t index = (start + position) % region;
    for (int i = 0; i < count; ++i)
    {
        destination[i] = source[index];
        if (++position == length)
        {
            position = 0;
            index = start % region;
        }
        else if (++index == region)
            index = 0;
    }
    return true;
}
}
