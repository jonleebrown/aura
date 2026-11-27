#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace aurora
{
namespace dsp
{
class GranularVoice
{
  public:
    static constexpr std::size_t MaxGrains = 16;
    static constexpr std::size_t WindowSize = 512;
    static constexpr float GrainDurationSeconds = 0.06f;
    static constexpr float GrainDensityHz = 33.333333f;

    bool Initialize(uint32_t sampleRate)
    {
        if (sampleRate == 0)
            return false;

        grainDurationSamples_ = std::max<std::size_t>(
            2,
            static_cast<std::size_t>(sampleRate * GrainDurationSeconds));
        sampleRate_ = static_cast<float>(sampleRate);
        for (std::size_t index = 0; index < WindowSize; ++index)
        {
            const float phase = static_cast<float>(index)
                              / static_cast<float>(WindowSize - 1);
            window_[index] = 0.5f
                           * (1.0f - std::cos(2.0f * pi * phase));
        }
        initialized_ = true;
        Reset();
        return true;
    }

    void Reset()
    {
        for (auto& grain : grains_)
            grain = Grain{};
        samplesUntilSpawn_ = 0.0f;
    }

    float Process(const float* buffer,
                  std::size_t regionFrames,
                  float start,
                  float length,
                  float& phase,
                  float speed,
                  float pitchRatio)
    {
        if (!initialized_ || buffer == nullptr || regionFrames == 0
            || length < 2.0f)
            return 0.0f;

        speed = std::fmax(-4.0f, std::fmin(speed, 4.0f));
        pitchRatio = std::fmax(0.125f, std::fmin(pitchRatio, 8.0f));
        const float spawnRate = GrainDensityHz
                              * std::max(1.0f, std::fabs(speed));
        const float spawnIntervalSamples = sampleRate_ / spawnRate;
        if (samplesUntilSpawn_ <= 0.0f)
        {
            Spawn(phase * length, length);
            samplesUntilSpawn_ += spawnIntervalSamples;
        }
        samplesUntilSpawn_ -= 1.0f;

        float output = 0.0f;
        for (auto& grain : grains_)
        {
            if (!grain.active)
                continue;

            const float windowPosition = grain.phase
                                       * static_cast<float>(WindowSize - 1);
            const auto windowIndex = static_cast<std::size_t>(windowPosition);
            const auto nextWindowIndex = std::min(windowIndex + 1,
                                                  WindowSize - 1);
            const float windowFraction = windowPosition
                                       - static_cast<float>(windowIndex);
            const float envelope = window_[windowIndex]
                                 + (window_[nextWindowIndex]
                                    - window_[windowIndex]) * windowFraction;
            const float readPosition = Wrap(grain.readPosition, length);
            output += Read(buffer,
                           regionFrames,
                           start + readPosition) * envelope;

            grain.readPosition = Wrap(grain.readPosition + pitchRatio, length);
            grain.phase += grain.phaseStep;
            if (grain.phase >= 1.0f)
                grain.active = false;
        }

        phase = Wrap(phase + speed / length, 1.0f);
        return output / std::max(1.0f, std::fabs(speed));
    }

  private:
    struct Grain
    {
        float readPosition = 0.0f;
        float phase = 0.0f;
        float phaseStep = 0.0f;
        bool active = false;
    };

    static constexpr float pi = 3.14159265358979323846f;

    static float Wrap(float position, float length)
    {
        position -= std::floor(position / length) * length;
        return position < 0.0f ? position + length : position;
    }

    static float Read(const float* buffer,
                      std::size_t regionFrames,
                      float position)
    {
        const float regionLength = static_cast<float>(regionFrames);
        position = Wrap(position, regionLength);
        const auto first = static_cast<std::size_t>(position);
        const auto second = (first + 1) % regionFrames;
        const float fraction = position - static_cast<float>(first);
        return buffer[first] + (buffer[second] - buffer[first]) * fraction;
    }

    void Spawn(float position, float length)
    {
        for (auto& grain : grains_)
        {
            if (grain.active)
                continue;

            grain.readPosition = Wrap(position, length);
            grain.phase = 0.0f;
            grain.phaseStep = 1.0f
                            / static_cast<float>(grainDurationSamples_);
            grain.active = true;
            return;
        }
    }

    Grain grains_[MaxGrains]{};
    float window_[WindowSize]{};
    std::size_t grainDurationSamples_ = 0;
    float sampleRate_ = 0.0f;
    float samplesUntilSpawn_ = 0.0f;
    bool initialized_ = false;
};
}
}
