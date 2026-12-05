#pragma once

#include <cstddef>
#include <cstdint>

namespace aurora
{
namespace dsp
{
class StartupAudioFade
{
  public:
    explicit StartupAudioFade(uint32_t sampleRate)
        : muteSamples_(sampleRate / 100),
          fadeSamples_(sampleRate / 20)
    {
    }

    void Process(float* left, float* right, std::size_t frames)
    {
        for (std::size_t i = 0; i < frames && position_ < muteSamples_ + fadeSamples_; ++i)
        {
            const float gain = position_ < muteSamples_ || fadeSamples_ == 0
                             ? 0.0f
                             : static_cast<float>(position_ - muteSamples_)
                                   / static_cast<float>(fadeSamples_);
            left[i] *= gain;
            right[i] *= gain;
            ++position_;
        }
    }

  private:
    const uint32_t muteSamples_;
    const uint32_t fadeSamples_;
    uint32_t position_ = 0;
};
}
}
