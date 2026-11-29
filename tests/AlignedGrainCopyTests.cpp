#include "aurora/dsp/AlignedGrainCopy.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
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

double Wrap(double position, double length)
{
    position -= std::floor(position / length) * length;
    return position < 0.0 ? position + length : position;
}
}

int main()
{
    for (const int region : {1, 2, 7, 37, 257})
    {
        std::vector<float> source(region), result(1300);
        for (int i = 0; i < region; ++i)
            source[i] = static_cast<float>(i - 9) / 257.0f;
        for (const int length : {1, 2, 5, 37, 411})
        for (const int start : {0, 1, 11, 259})
        for (const int begin : {-98765, -12, -1, 0, 1, 12345})
        {
            Require(aurora::dsp::CopyAlignedGrain(
                        source.data(), region, start, length, begin,
                        static_cast<int>(result.size()), result.data()),
                    "aligned window uses fast path");
            for (std::size_t i = 0; i < result.size(); ++i)
            {
                const double position = Wrap(begin + static_cast<double>(i), length);
                const auto index = static_cast<std::size_t>(Wrap(start + position, region));
                Require(result[i] == source[index], "grain sample matches reference");
            }
        }
    }

    float source[] = {1.0f, 2.0f};
    float result[] = {99.0f};
    for (double start : {0.25, -1.0, std::numeric_limits<double>::infinity()})
    {
        Require(!aurora::dsp::CopyAlignedGrain(source, 2, start, 2.0, 0, 1, result),
                "unsupported start falls back");
        Require(result[0] == 99.0f, "fallback leaves output untouched");
    }
    Require(!aurora::dsp::CopyAlignedGrain(source, 2, 0.0, 1.5, 0, 1, result),
            "fractional length falls back");
    Require(!aurora::dsp::CopyAlignedGrain(source, 0, 0.0, 1.0, 0, 1, result),
            "empty region falls back");
    return 0;
}
