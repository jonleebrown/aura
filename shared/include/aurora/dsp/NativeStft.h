#pragma once

#include "aurora/dsp/KarmaTuning.h"
#include "aurora/dsp/CmsisFft.h"

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace aurora::dsp
{
// Fixed-size building block, not yet a time-stretch or pitch-shift engine.
class NativeStft
{
  public:
    // Default sizes. The sizes in use come from KarmaTuning when Initialize
    // runs, up to the maximums below.
    static constexpr std::size_t fftSize = 1024;
    static constexpr std::size_t hopSize = 256;
    static constexpr std::size_t maxFftSize = KarmaTuning::maxFftSize;
    static constexpr std::size_t maxHopSize = KarmaTuning::maxHopSize;

    std::size_t Fft() const { return fft_size_; }
    std::size_t Hop() const { return hop_size_; }

    NativeStft() = default;
    NativeStft(const NativeStft&) = delete;
    NativeStft& operator=(const NativeStft&) = delete;
    ~NativeStft() { aurora_cmsis_fft_destroy(fft_); }

    bool Initialize()
    {
        aurora_cmsis_fft_destroy(fft_);
        fft_ = nullptr;
        fft_size_ = static_cast<std::size_t>(KarmaTuning::fftSize);
        hop_size_ = static_cast<std::size_t>(KarmaTuning::hopSize);
        fft_ = aurora_cmsis_fft_create(static_cast<int>(fft_size_));
        if (fft_ == nullptr)
            return false;
        constexpr float twoPi = 6.28318530717958647692f;
        for (std::size_t i = 0; i < fft_size_; ++i)
        {
            const float hann = 0.5f - 0.5f * std::cos(twoPi * i / fft_size_);
            switch (KarmaTuning::windowShape)
            {
                case 1:
                    window_[i] = std::sqrt(hann);
                    break;
                case 2:
                    window_[i] = 0.54f - 0.46f * std::cos(twoPi * i / fft_size_);
                    break;
                default:
                    window_[i] = hann;
                    break;
            }
        }
        // Overlap-add gain that makes the squared window sum to one.
        double overlapSum = 0.0;
        for (std::size_t i = 0; i < hop_size_; ++i)
            for (std::size_t j = i; j < fft_size_; j += hop_size_)
                overlapSum += static_cast<double>(window_[j]) * window_[j];
        gain_ = static_cast<float>(static_cast<double>(hop_size_) / overlapSum);
        Reset();
        return true;
    }

    void Reset()
    {
        for (float& sample : overlap_)
            sample = 0.0f;
    }

    // Spectrum uses CMSIS real-FFT packing: DC, Nyquist, then complex bins.
    float* Analyze(const float* input)
    {
        for (std::size_t i = 0; i < fft_size_; ++i)
            time_[i] = input[i] * window_[i];
        aurora_cmsis_fft_run(fft_, time_, spectrum_, 0);
        return spectrum_;
    }

    void Synthesize(float* output)
    {
        aurora_cmsis_fft_run(fft_, spectrum_, time_, 1);
        const float gain = gain_;
        for (std::size_t i = 0; i < fft_size_; ++i)
            overlap_[i] += time_[i] * window_[i] * gain;
        for (std::size_t i = 0; i < hop_size_; ++i)
            output[i] = overlap_[i];
        for (std::size_t i = 0; i < fft_size_ - hop_size_; ++i)
            overlap_[i] = overlap_[i + hop_size_];
        for (std::size_t i = fft_size_ - hop_size_; i < fft_size_; ++i)
            overlap_[i] = 0.0f;
    }

  private:
    void* fft_ = nullptr;
    std::size_t fft_size_ = fftSize;
    std::size_t hop_size_ = hopSize;
    float gain_ = 2.0f / 3.0f;
    float window_[maxFftSize]{};
    float time_[maxFftSize]{};
    float spectrum_[maxFftSize]{};
    float overlap_[maxFftSize]{};
};
}
