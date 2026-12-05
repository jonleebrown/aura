#pragma once

#include "aurora/dsp/GranularConfig.h"
#include "aurora/dsp/GrainPitch.h"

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
    static constexpr std::size_t WindowCount = 8;
    static constexpr float GrainDurationSeconds = 0.06f;
    static constexpr float GrainDensityHz = 33.333333f;

    bool Initialize(uint32_t sampleRate,
                    const GranularConfig& config = GranularConfig{})
    {
        if (sampleRate == 0 || !config.IsValid()
            || config.minFrequencyHz >= static_cast<float>(sampleRate) * 0.5f
            || config.maxFrequencyHz >= static_cast<float>(sampleRate) * 0.5f)
            return false;

        sampleRate_ = static_cast<float>(sampleRate);
        config_ = config;
        positionSpreadUsesLoopFraction_ = false;
        if (config.positionSpreadChancePercent > 50.0f)
            config_.grainAlignmentMs = 0.0f;
        UpdateDuration(config.grainDurationMs, config.grainDurationVariationPercent);
        cachedMinFrequencyHz_ = -1.0f;
        cachedMaxFrequencyHz_ = -1.0f;
        float windowSum[WindowCount]{};
        for (std::size_t index = 0; index < WindowSize; ++index)
        {
            const float phase = static_cast<float>(index)
                              / static_cast<float>(WindowSize - 1);
            const float hann = 0.5f * (1.0f - std::cos(2.0f * pi * phase));
            window_[0][index] = hann;
            window_[1][index] = 1.0f - std::fabs(2.0f * phase - 1.0f);
            window_[2][index] = std::sqrt(hann);
            window_[3][index] = phase;
            window_[4][index] = 1.0f - phase;
            window_[5][index] = std::floor(phase * 8.0f) / 8.0f;
            window_[6][index] = 1.0f - window_[5][index];
            window_[7][index] = 1.0f;
            for (std::size_t shape = 0; shape < WindowCount; ++shape)
                windowSum[shape] += window_[shape][index];
        }
        for (std::size_t shape = 0; shape < WindowCount; ++shape)
            windowMean_[shape] = windowSum[shape] / static_cast<float>(WindowSize - 1);
        UpdateOverlap(config.overlap);
        initialized_ = true;
        Reset();
        return true;
    }

    void Reset()
    {
        for (auto& grain : grains_)
            grain = Grain{};
        samplesUntilSpawn_ = 0.0f;
        previousSpawnInterval_ = 0.0f;
    }

    void SetDuration(float durationMs, float variationPercent)
    {
        if (durationMs != config_.grainDurationMs
            || variationPercent != config_.grainDurationVariationPercent)
            UpdateDuration(durationMs, variationPercent);
    }

    void SetDurationChance(float chancePercent)
    {
        if (chancePercent != config_.grainDurationChancePercent)
        {
            config_.grainDurationChancePercent = chancePercent;
            UpdateDuration(config_.grainDurationMs, config_.grainDurationVariationPercent);
        }
    }

    void SetPositionOptions(float spreadMs, float alignmentMs, float chancePercent)
    {
        config_.positionSpreadMs = spreadMs;
        positionSpreadUsesLoopFraction_ = false;
        config_.grainAlignmentMs = alignmentMs;
        config_.positionSpreadChancePercent = chancePercent;
    }

    void SetPositionOptionsLoopFraction(float fraction, float alignmentMs, float chancePercent)
    {
        positionSpreadLoopFraction_ = fraction;
        positionSpreadUsesLoopFraction_ = true;
        config_.grainAlignmentMs = alignmentMs;
        config_.positionSpreadChancePercent = chancePercent;
    }

    void SetOverlapJitter(float percent) { config_.overlapJitterPercent = percent; }

    void SetOverlapAndInterpolation(float overlap, int interpolation)
    {
        if (overlap != config_.overlap)
            UpdateOverlap(overlap);
        config_.interpolation = interpolation;
    }

    void SetPositionSeed(uint32_t seed) { positionRandomState_ = seed; }
    void SetRhythmSeeds(uint32_t durationSeed, uint32_t jitterSeed)
    {
        randomState_ = durationSeed;
        jitterRandomState_ = jitterSeed;
    }

    void SetPitchSeed(uint32_t pitchSeed)
    {
        pitchRandomState_ = pitchSeed;
    }

    void SetPitchSpread(float semitones, float chancePercent)
    {
        config_.pitchSpreadSemitones = semitones;
        config_.pitchSpreadChancePercent = chancePercent;
    }

    void SetVolumeAndWindow(float percent, int windowShape)
    {
        config_.grainVolumeSpreadPercent = percent;
        if (windowShape != config_.windowShape)
        {
            config_.windowShape = windowShape;
            UpdateOverlap(config_.overlap);
        }
    }

    void SetVolumeSeed(uint32_t seed) { volumeRandomState_ = seed; }

    void SetFrequencyRange(float minimumHz, float maximumHz)
    {
        config_.minFrequencyHz = minimumHz;
        config_.maxFrequencyHz = maximumHz;
    }

    static float VaryDuration(float durationMs, float variationPercent, float unit)
    {
        return std::fmax(2.0f, std::fmin(2000.0f, durationMs
            * (1.0f + (2.0f * unit - 1.0f) * variationPercent * 0.01f)));
    }

    float Process(const float* buffer,
                  std::size_t regionFrames,
                  float start,
                  float length,
                  float& phase,
                  float speed,
                  float pitchRatio,
                  float* oppositeOutput = nullptr)
    {
        if (oppositeOutput != nullptr)
            *oppositeOutput = 0.0f;
        if (!initialized_ || buffer == nullptr || regionFrames == 0
            || length < 2.0f)
            return 0.0f;

        speed = std::fmax(-4.0f, std::fmin(speed, 4.0f));
        pitchRatio = std::fmax(0.125f, std::fmin(pitchRatio, 8.0f));
        const float spawnRate = spawnRate_
                              * std::max(1.0f, std::fabs(speed));
        const float nominalInterval = sampleRate_ / spawnRate;
        const float spawnIntervalSamples = std::max(nominalInterval,
                                                     maximumDurationSamples_ / 15.0f);
        if (previousSpawnInterval_ > 0.0f && samplesUntilSpawn_ > 0.0f
            && spawnIntervalSamples != previousSpawnInterval_)
            samplesUntilSpawn_ *= spawnIntervalSamples / previousSpawnInterval_;
        previousSpawnInterval_ = spawnIntervalSamples;
        if (samplesUntilSpawn_ <= 0.0f)
        {
            Spawn(buffer, regionFrames, start, phase * length, length, pitchRatio,
                  gain_ * durationGain_ * (spawnIntervalSamples / nominalInterval));
            float interval = spawnIntervalSamples;
            if (config_.overlapJitterPercent > 0.0f)
                interval *= 1.0f + (2.0f * RandomUnit(jitterRandomState_) - 1.0f)
                                  * config_.overlapJitterPercent * 0.01f;
            samplesUntilSpawn_ += std::max(1.0f, std::max(interval,
                                                         maximumDurationSamples_ / 15.0f));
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
            const float* window = window_[grain.windowShape];
            float envelope = window[windowIndex]
                           + (window[nextWindowIndex]
                              - window[windowIndex]) * windowFraction;
            if (grain.windowShape == 7)
                envelope = std::fmin(1.0f, std::fmin(grain.phase,
                    1.0f - grain.phase) / grain.edgeFadePhase);
            const float grainLength = grain.fullRegion
                                    ? static_cast<float>(regionFrames) : length;
            const float readPosition = Wrap(grain.readPosition, grainLength);
            float sample = Read(buffer, regionFrames,
                                (grain.fullRegion ? 0.0f : start) + readPosition,
                                grain.interpolation);
            if (grain.highPassEnabled)
            {
                if (!grain.filterInitialized)
                    grain.highPassPreviousInput = sample;
                const float filtered = grain.highPassFeed
                                     * (sample - grain.highPassPreviousInput)
                                     + grain.highPassFeedback * grain.highPassOutput;
                grain.highPassPreviousInput = sample;
                grain.highPassOutput = filtered;
                sample = filtered;
            }
            if (grain.lowPassEnabled)
            {
                if (!grain.filterInitialized)
                    grain.lowPassPreviousInput = grain.lowPassOutput = sample;
                const float filtered = grain.lowPassFeed
                                     * (sample + grain.lowPassPreviousInput)
                                     + grain.lowPassFeedback * grain.lowPassOutput;
                grain.lowPassPreviousInput = sample;
                grain.lowPassOutput = filtered;
                sample = filtered;
            }
            grain.filterInitialized = true;
            const float contribution = sample * envelope * grain.gain;
            output += contribution;

            grain.readPosition = Wrap(grain.readPosition
                + pitchRatio * grain.pitchMultiplier, grainLength);
            grain.phase += grain.phaseStep;
            if (grain.phase >= 1.0f)
                grain.active = false;
        }

        phase = Wrap(phase + speed / length, 1.0f);
        const float speedGain = std::max(1.0f, std::fabs(speed));
        return output / speedGain;
    }

  private:
    struct Grain
    {
        float readPosition = 0.0f;
        float phase = 0.0f;
        float phaseStep = 0.0f;
        float gain = 1.0f;
        float pitchMultiplier = 1.0f;
        float edgeFadePhase = 0.0f;
        int interpolation = 0;
        int windowShape = 0;
        float highPassFeed = 0.0f;
        float highPassFeedback = 0.0f;
        float lowPassFeed = 0.0f;
        float lowPassFeedback = 0.0f;
        float highPassPreviousInput = 0.0f;
        float highPassOutput = 0.0f;
        float lowPassPreviousInput = 0.0f;
        float lowPassOutput = 0.0f;
        bool filterInitialized = false;
        bool highPassEnabled = false;
        bool lowPassEnabled = false;
        bool fullRegion = false;
        bool active = false;
    };

    static constexpr float pi = 3.14159265358979323846f;

    static float RandomUnit(uint32_t& state)
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) * (1.0f / 16777215.0f);
    }

    static bool Chance(float percent, uint32_t& state)
    {
        return percent >= 100.0f || (percent > 0.0f && RandomUnit(state) < percent * 0.01f);
    }

    void UpdateFilterCoefficients()
    {
        if (cachedMinFrequencyHz_ != config_.minFrequencyHz)
        {
            cachedMinFrequencyHz_ = config_.minFrequencyHz;
            if (cachedMinFrequencyHz_ > 0.0f)
            {
                const float k = std::tan(pi * cachedMinFrequencyHz_ / sampleRate_);
                highPassFeed_ = 1.0f / (1.0f + k);
                highPassFeedback_ = (1.0f - k) / (1.0f + k);
            }
        }
        if (cachedMaxFrequencyHz_ != config_.maxFrequencyHz)
        {
            cachedMaxFrequencyHz_ = config_.maxFrequencyHz;
            if (cachedMaxFrequencyHz_ > 0.0f)
            {
                const float k = std::tan(pi * cachedMaxFrequencyHz_ / sampleRate_);
                lowPassFeed_ = k / (1.0f + k);
                lowPassFeedback_ = (1.0f - k) / (1.0f + k);
            }
        }
    }

    void UpdateOverlap(float overlap)
    {
        config_.overlap = overlap;
        gain_ = config_.windowShape == 0 && overlap == 2.0f
              ? 1.0f : 1.0f / (std::max(1.0f, overlap)
                               * windowMean_[config_.windowShape]);
        spawnRate_ = overlap * sampleRate_
                   / static_cast<float>(grainDurationSamples_);
    }

    void UpdateDuration(float durationMs, float variationPercent)
    {
        config_.grainDurationMs = durationMs;
        config_.grainDurationVariationPercent = variationPercent;
        grainDurationSamples_ = std::max<std::size_t>(
            2, static_cast<std::size_t>(sampleRate_ * durationMs * 0.001f));
        spawnRate_ = config_.overlap * sampleRate_
                   / static_cast<float>(grainDurationSamples_);
        const float variation = variationPercent * 0.01f;
        const float low = durationMs * (1.0f - variation);
        const float high = durationMs * (1.0f + variation);
        const float width = 2.0f * durationMs * variation;
        float mean = durationMs;
        if (width > 0.0f)
        {
            const float below = std::fmax(0.0f, 2.0f - low);
            const float above = std::fmax(0.0f, high - 2000.0f);
            mean += (below * below - above * above) / (2.0f * width);
        }
        mean = durationMs + (mean - durationMs) * config_.grainDurationChancePercent * 0.01f;
        durationGain_ = durationMs / mean;
        maximumDurationSamples_ = (config_.grainDurationChancePercent > 0.0f
                                  ? std::fmin(2000.0f, high) : durationMs)
                                 * sampleRate_ * 0.001f;
    }

    static float Wrap(float position, float length)
    {
        position -= std::floor(position / length) * length;
        return position < 0.0f ? position + length : position;
    }

    float Read(const float* buffer,
               std::size_t regionFrames,
               float position, int interpolation) const
    {
        const float regionLength = static_cast<float>(regionFrames);
        position = Wrap(position, regionLength);
        const auto first = static_cast<std::size_t>(position);
        const auto second = (first + 1) % regionFrames;
        const float fraction = position - static_cast<float>(first);
        if (interpolation == 2)
            return buffer[fraction < 0.5f ? first : second];
        if (interpolation == 0)
            return buffer[first] + (buffer[second] - buffer[first]) * fraction;
        const auto previous = (first + regionFrames - 1) % regionFrames;
        const auto next = (second + 1) % regionFrames;
        const float a = -0.5f * buffer[previous] + 1.5f * buffer[first]
                      - 1.5f * buffer[second] + 0.5f * buffer[next];
        const float b = buffer[previous] - 2.5f * buffer[first]
                      + 2.0f * buffer[second] - 0.5f * buffer[next];
        const float c = 0.5f * (buffer[second] - buffer[previous]);
        return ((a * fraction + b) * fraction + c) * fraction + buffer[first];
    }

    float AlignPosition(const float* buffer, std::size_t regionFrames,
                        float start, float length, float position,
                        float pitchRatio, float candidateRatio, bool fullRegion) const
    {
        const Grain* reference = nullptr;
        float bestWeight = 0.0f;
        for (const auto& grain : grains_)
        {
            if (!grain.active)
                continue;
            const float weight = 1.0f - std::fabs(2.0f * grain.phase - 1.0f);
            if (weight > bestWeight)
            {
                bestWeight = weight;
                reference = &grain;
            }
        }
        if (reference == nullptr)
            return position;

        constexpr int points = 8;
        constexpr int candidatesEachSide = 8;
        float referenceSamples[points];
        const float referenceLength = reference->fullRegion
                                    ? static_cast<float>(regionFrames) : length;
        const float candidateLength = fullRegion ? static_cast<float>(regionFrames) : length;
        for (int i = 0; i < points; ++i)
            referenceSamples[i] = Read(buffer, regionFrames,
                (reference->fullRegion ? 0.0f : start)
                + Wrap(reference->readPosition
                    + i * 4.0f * pitchRatio * reference->pitchMultiplier, referenceLength),
                reference->interpolation);
        const float radius = config_.grainAlignmentMs * sampleRate_ * 0.001f;
        float bestPosition = position;
        float bestError = 0.0f;
        for (int candidate = 0; candidate <= candidatesEachSide * 2; ++candidate)
        {
            const int offset = candidate == 0 ? 0
                             : (candidate + 1) / 2 * (candidate % 2 ? -1 : 1);
            const float candidatePosition = Wrap(position
                + radius * static_cast<float>(offset) / candidatesEachSide, candidateLength);
            float error = 0.0f;
            for (int i = 0; i < points; ++i)
            {
                const float sample = Read(buffer, regionFrames, (fullRegion ? 0.0f : start)
                    + Wrap(candidatePosition + i * 4.0f * candidateRatio, candidateLength),
                    config_.interpolation);
                const float difference = sample - referenceSamples[i];
                error += difference * difference;
            }
            if (candidate == 0 || error < bestError)
            {
                bestError = error;
                bestPosition = candidatePosition;
            }
        }
        return bestPosition;
    }

    void Spawn(const float* buffer, std::size_t regionFrames, float start,
               float position, float length, float pitchRatio, float gain)
    {
        for (auto& grain : grains_)
        {
            if (grain.active)
                continue;

            if (config_.grainVolumeSpreadPercent > 0.0f
                && RandomUnit(volumeRandomState_)
                    < config_.grainVolumeSpreadPercent * 0.005f)
                return;
            const float spreadSamples = positionSpreadUsesLoopFraction_
                ? positionSpreadLoopFraction_ * static_cast<float>(regionFrames)
                : config_.positionSpreadMs * sampleRate_ * 0.001f;
            const bool fullRegion = spreadSamples > 0.0f
                && Chance(config_.positionSpreadChancePercent, positionRandomState_);
            if (fullRegion)
            {
                position += start;
                positionRandomState_ ^= positionRandomState_ << 13;
                positionRandomState_ ^= positionRandomState_ >> 17;
                positionRandomState_ ^= positionRandomState_ << 5;
                const float unit = static_cast<float>(positionRandomState_ >> 8)
                                 * (1.0f / 16777215.0f);
                position += (2.0f * unit - 1.0f)
                          * spreadSamples;
            }
            position = Wrap(position, fullRegion ? static_cast<float>(regionFrames) : length);
            if (config_.grainAlignmentMs > 0.0f)
                position = AlignPosition(buffer, regionFrames, start, length,
                                         position, pitchRatio, pitchRatio, fullRegion);
            float pitchMultiplier = 1.0f;
            const int range = static_cast<int>(std::floor(config_.pitchSpreadSemitones));
            if (range > 0 && Chance(config_.pitchSpreadChancePercent, pitchRandomState_))
            {
                const int midi = config_.pitchScale == 0 ? 0
                    : GrainPitch::DetectMidi(buffer, regionFrames,
                        fullRegion ? 0.0f : start,
                        fullRegion ? static_cast<float>(regionFrames) : length,
                        position, sampleRate_, pitchRatio);
                const int offset = GrainPitch::SelectOffset(
                    midi, config_.pitchRoot, config_.pitchScale, range,
                    RandomUnit(pitchRandomState_));
                pitchMultiplier = std::pow(2.0f, static_cast<float>(offset) / 12.0f);
            }
            grain = Grain{};
            grain.fullRegion = fullRegion;
            UpdateFilterCoefficients();
            grain.highPassEnabled = config_.minFrequencyHz > 0.0f;
            grain.lowPassEnabled = config_.maxFrequencyHz > 0.0f;
            grain.highPassFeed = highPassFeed_;
            grain.highPassFeedback = highPassFeedback_;
            grain.lowPassFeed = lowPassFeed_;
            grain.lowPassFeedback = lowPassFeedback_;
            grain.gain = gain;
            if (Chance(config_.grainVolumeSpreadPercent, volumeRandomState_))
                grain.gain *= 1.0f - config_.grainVolumeSpreadPercent * 0.01f
                                   * RandomUnit(volumeRandomState_);
            grain.windowShape = config_.windowShape;
            grain.pitchMultiplier = pitchMultiplier;
            grain.interpolation = config_.interpolation;
            grain.readPosition = position;
            grain.phase = 0.0f;
            std::size_t durationSamples = grainDurationSamples_;
            if (config_.grainDurationVariationPercent > 0.0f
                && Chance(config_.grainDurationChancePercent, randomState_))
            {
                randomState_ ^= randomState_ << 13;
                randomState_ ^= randomState_ >> 17;
                randomState_ ^= randomState_ << 5;
                const float unit = static_cast<float>(randomState_ >> 8)
                                 * (1.0f / 16777215.0f);
                const float durationMs = VaryDuration(
                    config_.grainDurationMs, config_.grainDurationVariationPercent, unit);
                durationSamples = std::max<std::size_t>(
                    2, static_cast<std::size_t>(durationMs * sampleRate_ * 0.001f));
            }
            grain.phaseStep = 1.0f / static_cast<float>(durationSamples);
            if (grain.windowShape == 7)
            {
                grain.edgeFadePhase = std::fmin(0.5f,
                    sampleRate_ * 0.001f / static_cast<float>(durationSamples));
                grain.gain *= windowMean_[7] / (1.0f - grain.edgeFadePhase);
            }
            grain.active = true;
            return;
        }
    }

    Grain grains_[MaxGrains]{};
    float window_[WindowCount][WindowSize]{};
    std::size_t grainDurationSamples_ = 0;
    float sampleRate_ = 0.0f;
    GranularConfig config_{};
    float spawnRate_ = GrainDensityHz;
    float gain_ = 1.0f;
    float windowMean_[WindowCount]{};
    float durationGain_ = 1.0f;
    float maximumDurationSamples_ = 0.0f;
    uint32_t randomState_ = 0xA341316Cu;
    uint32_t jitterRandomState_ = 0x6C8E9CF5u;
    uint32_t positionRandomState_ = 0xC8013EA4u;
    uint32_t pitchRandomState_ = 0xAD90777Du;
    uint32_t volumeRandomState_ = 0xB5297A4Du;
    float highPassFeed_ = 0.0f;
    float highPassFeedback_ = 0.0f;
    float lowPassFeed_ = 0.0f;
    float lowPassFeedback_ = 0.0f;
    float cachedMinFrequencyHz_ = -1.0f;
    float cachedMaxFrequencyHz_ = -1.0f;
    float samplesUntilSpawn_ = 0.0f;
    float previousSpawnInterval_ = 0.0f;
    float positionSpreadLoopFraction_ = 0.0f;
    bool positionSpreadUsesLoopFraction_ = false;
    bool initialized_ = false;
};
}
}
