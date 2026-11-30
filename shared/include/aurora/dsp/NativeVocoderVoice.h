#pragma once

#include "aurora/dsp/KarmaTuning.h"
#include "aurora/dsp/NativeStft.h"

#include <cmath>
#include <cstddef>

namespace aurora::dsp
{
class NativeVocoderVoice
{
  public:
    struct OutputSample
    {
        float sample = 0.0f;
        double position = 0.0;
    };

    bool Initialize(int sampleRate)
    {
        if (sampleRate != 48000 || !stft_.Initialize())
            return false;
        fft = stft_.Fft();
        hop = stft_.Hop();
        bins = fft / 2 + 1;
        outputRead_ = hop;
        return true;
    }

    void Reset(double position, float, float)
    {
        position_ = position;
        previousGrainPosition_ = position;
        previousStep_ = 1.0f;
        outputRead_ = hop;
        initialized_ = false;
#if defined(KARMA_NATIVE_TRANSIENT_RESET)
        for (float& energy : previousEnergy_)
            energy = 0.0f;
#if defined(KARMA_NATIVE_TRANSIENT_ADAPTIVE)
        transientReferenceEnergy_ = 0.0f;
#endif
#endif
        stft_.Reset();
    }

    bool Pop(const float* buffer, std::size_t regionFrames, double windowStart,
             double windowFrames, float speed, float pitch, OutputSample& output)
    {
        if (buffer == nullptr || regionFrames == 0 || !std::isfinite(windowStart)
            || !std::isfinite(windowFrames) || windowFrames < 1.0
            || !std::isfinite(speed) || !std::isfinite(pitch) || pitch <= 0.0f
            || !std::isfinite(position_))
            return false;

        if (outputRead_ == hop)
        {
            if (!initialized_)
            {
                for (int i = 3; i > 0; --i)
                    ProcessGrain(buffer, regionFrames, windowStart, windowFrames,
                                 position_ - i * hop * speed,
                                 speed < 0.0f ? -pitch : pitch);
            }
            ProcessGrain(buffer, regionFrames, windowStart, windowFrames,
                         position_, speed < 0.0f ? -pitch : pitch);
            outputRead_ = 0;
        }
        output.sample = output_[outputRead_++];
        output.position = Wrap(position_, windowFrames);
        position_ += speed;
        return true;
    }

  private:
    static constexpr std::size_t maxFft = NativeStft::maxFftSize;
    static constexpr std::size_t maxBins = maxFft / 2 + 1;
    static constexpr float pi = 3.14159265358979323846f;
    static constexpr float twoPi = 2.0f * pi;

    static double Wrap(double value, double length)
    {
        value -= std::floor(value / length) * length;
        return value < 0.0 ? value + length : value;
    }

    static float WrapPhase(float value)
    {
        return std::remainder(value, twoPi);
    }

    void ProcessGrain(const float* buffer, std::size_t regionFrames,
                      double windowStart, double windowFrames,
                      double grainPosition, float step)
    {
        const bool cubic = KarmaTuning::interpolation != 0;
        for (std::size_t i = 0; i < fft; ++i)
        {
            const double loopPosition = Wrap(grainPosition + i * step, windowFrames);
            const double source = Wrap(windowStart + loopPosition, regionFrames);
            const auto first = static_cast<std::size_t>(source);
            const auto second = first + 1 < regionFrames ? first + 1 : 0;
            const float fraction = static_cast<float>(source - first);
            if (cubic)
            {
                const auto before = first > 0 ? first - 1 : regionFrames - 1;
                const auto after = second + 1 < regionFrames ? second + 1 : 0;
                const float p0 = buffer[before], p1 = buffer[first];
                const float p2 = buffer[second], p3 = buffer[after];
                input_[i] = p1 + 0.5f * fraction
                    * (p2 - p0 + fraction
                        * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3
                           + fraction * (3.0f * (p1 - p2) + p3 - p0)));
            }
            else
                input_[i] = buffer[first] + (buffer[second] - buffer[first]) * fraction;
        }

        float* spectrum = stft_.Analyze(input_);
        energy_[0] = spectrum[0] * spectrum[0];
        energy_[bins - 1] = spectrum[1] * spectrum[1];
#if defined(KARMA_NATIVE_TRANSIENT_RESET)
        float spectralIncrease = 0.0f;
        float spectralEnergy = 0.0f;
#endif
        float maximumEnergy = 0.0f;
        for (std::size_t k = 1; k < bins - 1; ++k)
        {
            const float real = spectrum[2 * k];
            const float imag = spectrum[2 * k + 1];
            energy_[k] = real * real + imag * imag;
            maximumEnergy = std::fmax(maximumEnergy, energy_[k]);
            phase_[k] = std::atan2(imag, real);
#if defined(KARMA_NATIVE_TRANSIENT_RESET)
            spectralEnergy += energy_[k];
            spectralIncrease += std::fmax(0.0f, energy_[k] - previousEnergy_[k]);
            previousEnergy_[k] = energy_[k];
#endif
        }

        const double displacement = grainPosition - previousGrainPosition_;
        const float analysisHop = static_cast<float>(displacement / previousStep_);
        const bool directionChanged = (step < 0.0f) != (previousStep_ < 0.0f);
#if defined(KARMA_NATIVE_TRANSIENT_RESET)
#if defined(KARMA_NATIVE_TRANSIENT_ADAPTIVE)
        transientReferenceEnergy_ = std::fmax(
            spectralEnergy,
            transientReferenceEnergy_ * KarmaTuning::TransientDecay(
                                            static_cast<int>(hop)));
        const float transientFloor = std::fmax(
            1.0e-20f,
            transientReferenceEnergy_ * 0.01f * KarmaTuning::transientFloorPercent);
#else
        constexpr float transientFloor = 0.001f;
#endif
        const int percent = KarmaTuning::transientPercent;
        const bool transient = percent > 0 && initialized_ && !directionChanged
                            && std::fabs(analysisHop) >= 1.0f
                            && (percent >= 100
                                || (spectralEnergy > transientFloor
                                    && spectralIncrease
                                           > KarmaTuning::TransientThreshold(
                                                 percent)
                                                 * spectralEnergy));
#else
        constexpr bool transient = false;
#endif
        const float quietDb = KarmaTuning::quietBinFloorDb;
        const bool gateQuiet = quietDb > -120.0f;
        const float quietEnergy = gateQuiet
            ? maximumEnergy * std::pow(10.0f, 0.1f * quietDb) : 0.0f;
        std::size_t peakCount = 0;
        const bool peakLocking = KarmaTuning::peakLocking != 0;
        for (std::size_t k = 1; k < bins - 1; ++k)
        {
            if (gateQuiet && energy_[k] < quietEnergy)
                continue;
            if (!peakLocking
                || (energy_[k] >= energy_[k - 1] && energy_[k] > energy_[k + 1]))
                peaks_[peakCount++] = k;
        }
        if (peakCount == 0)
            peaks_[peakCount++] = 1;

        for (std::size_t p = 0; p < peakCount; ++p)
        {
            const std::size_t k = peaks_[p];
            if (!initialized_ || directionChanged || transient)
                peakPhase_[p] = phase_[k];
            else
            {
                const float omega = twoPi * static_cast<float>(k) / fft;
                float frequency = omega;
                if (std::fabs(analysisHop) >= 1.0f)
                    frequency += WrapPhase(phase_[k] - previousPhase_[k]
                                           - omega * analysisHop) / analysisHop;
                else if (energy_[k] > 0.0f && k > 1 && k + 1 < bins - 1)
                {
                    const bool upper = energy_[k + 1] > energy_[k - 1];
                    const float ratio = std::sqrt(
                        energy_[upper ? k + 1 : k - 1] / energy_[k]);
                    const float offset = (2.0f * ratio - 1.0f) / (1.0f + ratio);
                    frequency += (upper ? offset : -offset) * twoPi / fft;
                }
                peakPhase_[p] = WrapPhase(synthesisPhase_[k] + frequency * hop);
            }
        }

        std::size_t nearest = 0;
        for (std::size_t k = 1; k < bins - 1; ++k)
        {
            if (gateQuiet && energy_[k] < quietEnergy)
            {
                // Quiet bins keep their analysis phase, which also saves the
                // rotation.
                synthesisPhase_[k] = phase_[k];
                previousPhase_[k] = phase_[k];
                continue;
            }
            while (nearest + 1 < peakCount
                   && 2 * k > peaks_[nearest] + peaks_[nearest + 1])
                ++nearest;
            const std::size_t peak = peaks_[nearest];
            const float target = WrapPhase(peakPhase_[nearest]
                                           + phase_[k] - phase_[peak]);
            synthesisPhase_[k] = target;
            previousPhase_[k] = phase_[k];
            const float rotation = WrapPhase(target - phase_[k]);
            const float real = spectrum[2 * k];
            const float imag = spectrum[2 * k + 1];
            const float c = std::cos(rotation);
            const float s = std::sin(rotation);
            spectrum[2 * k] = real * c - imag * s;
            spectrum[2 * k + 1] = real * s + imag * c;
        }
        stft_.Synthesize(output_);
        previousGrainPosition_ = grainPosition;
        previousStep_ = step;
        initialized_ = true;
    }

    NativeStft stft_;
    std::size_t fft = NativeStft::fftSize;
    std::size_t hop = NativeStft::hopSize;
    std::size_t bins = NativeStft::fftSize / 2 + 1;
    float input_[maxFft]{};
    float output_[NativeStft::maxHopSize]{};
    float energy_[maxBins]{};
    float phase_[maxBins]{};
    float previousPhase_[maxBins]{};
    float synthesisPhase_[maxBins]{};
    std::size_t peaks_[maxBins]{};
    float peakPhase_[maxBins]{};
#if defined(KARMA_NATIVE_TRANSIENT_RESET)
    float previousEnergy_[maxBins]{};
#if defined(KARMA_NATIVE_TRANSIENT_ADAPTIVE)
    float transientReferenceEnergy_ = 0.0f;
#endif
#endif
    double position_ = 0.0;
    double previousGrainPosition_ = 0.0;
    float previousStep_ = 1.0f;
    std::size_t outputRead_ = NativeStft::hopSize;
    bool initialized_ = false;
};
}
