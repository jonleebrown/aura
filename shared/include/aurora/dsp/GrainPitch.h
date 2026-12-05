#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace aurora
{
namespace dsp
{
class GrainPitch
{
  public:
    static int DetectMidi(const float* buffer, std::size_t regionFrames,
                          float start, float length, float position,
                          float sampleRate, float pitchRatio)
    {
        constexpr int stride = 6;
        constexpr int comparisons = 96;
        constexpr int maxLag = 200;
        float samples[comparisons + maxLag + 1];
        position = Wrap(position, length);
        start = Wrap(start, static_cast<float>(regionFrames));
        for (int i = 0; i <= comparisons + maxLag; ++i)
        {
            float absolute = start + position;
            if (absolute >= static_cast<float>(regionFrames))
            {
                absolute -= static_cast<float>(regionFrames);
                if (absolute >= static_cast<float>(regionFrames))
                    absolute = Wrap(absolute, static_cast<float>(regionFrames));
            }
            const auto index = static_cast<std::size_t>(absolute);
            samples[i] = buffer[index];
            position += stride;
            if (position >= length)
                position = length > stride ? position - length : Wrap(position, length);
        }

        float energy = 0.0f;
        for (int i = 0; i < comparisons; ++i)
            energy += samples[i] * samples[i];
        if (energy < 1.0e-12f)
            return FrequencyToMidi(440.0f * pitchRatio);

        int minLag = static_cast<int>(sampleRate / (stride * 2000.0f));
        if (minLag < 2)
            minLag = 2;
        int lastLag = static_cast<int>(sampleRate / (stride * 40.0f));
        if (lastLag > maxLag)
            lastLag = maxLag;
        float previous = 1.0e30f;
        float best = 1.0e30f;
        float bestLag = static_cast<float>(minLag);
        float previousPrevious = previous;
        for (int lag = minLag - 1; lag <= lastLag; ++lag)
        {
            float difference = 0.0f;
            float lagEnergy = 0.0f;
            for (int i = 0; i < comparisons; ++i)
            {
                const float other = samples[i + lag];
                const float delta = samples[i] - other;
                difference += delta * delta;
                lagEnergy += other * other;
            }
            const float score = difference / (energy + lagEnergy + 1.0e-20f);
            if (lag >= minLag && score < best)
            {
                best = score;
                bestLag = static_cast<float>(lag);
            }
            if (lag > minLag && previous < previousPrevious
                && previous <= score && previous < 0.3f)
            {
                bestLag = static_cast<float>(lag - 1);
                const float denominator = previousPrevious - 2.0f * previous + score;
                if (denominator > 1.0e-12f)
                    bestLag += 0.5f * (previousPrevious - score) / denominator;
                break;
            }
            previousPrevious = previous;
            previous = score;
        }
        return FrequencyToMidi(sampleRate / (stride * bestLag) * pitchRatio);
    }

    static bool InScale(int midi, int root, int scale)
    {
        static const uint16_t masks[] = {0x0fff, 0x0ab5, 0x05ad, 0x0295, 0x04a9};
        const int pitchClass = ((midi - root) % 12 + 12) % 12;
        return (masks[scale] & (1u << pitchClass)) != 0;
    }

    static int SelectOffset(int midi, int root, int scale, int range, float unit)
    {
        int count = 0;
        for (int offset = -range; offset <= range; ++offset)
            if (offset != 0 && InScale(midi + offset, root, scale))
                ++count;
        if (count == 0)
            return 0;
        int selected = static_cast<int>(unit * count);
        if (selected >= count)
            selected = count - 1;
        for (int offset = -range; offset <= range; ++offset)
            if (offset != 0 && InScale(midi + offset, root, scale) && selected-- == 0)
                return offset;
        return 0;
    }

  private:
    static float Wrap(float position, float length)
    {
        position -= std::floor(position / length) * length;
        return position < 0.0f ? position + length : position;
    }
    static int FrequencyToMidi(float frequency)
    {
        return static_cast<int>(std::floor(69.0f + 12.0f * std::log2(frequency / 440.0f)
                                           + 0.5f));
    }
};
}
}
