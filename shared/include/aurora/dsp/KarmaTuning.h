#pragma once

#include <cmath>
#include <cstddef>

namespace aurora::dsp
{
// Runtime sound-quality settings. Defaults reproduce the previously fixed
// values. Set these before the looper is initialized (the FFT size and hop
// are copied at initialization); the others are read while playing.
#if !defined(KARMA_NATIVE_MAX_FFT)
#define KARMA_NATIVE_MAX_FFT 2048
#endif

struct KarmaTuning
{
    // Firmware builds default to 1024 so the looper fits in DTCM; 2048 moves
    // it to AXI SRAM.
    static constexpr std::size_t maxFftSize = KARMA_NATIVE_MAX_FFT;
    static constexpr std::size_t maxHopSize = 512;
    static constexpr float sampleRate = 48000.0f;

    static inline int fftSize = 1024;
    static inline int hopSize = 256;
    // Window used for both analysis and synthesis: 0 Hann, 1 sqrt-Hann
    // (narrower mainlobe in the product, a Hann overall), 2 Hamming.
    static inline int windowShape = 0;
    // Resampling of the loop into each grain: 0 linear, 1 cubic (Catmull-Rom).
    static inline int interpolation = 1;
    // Bins this far (dB) below the loudest bin keep their analysis phase
    // instead of being phase-propagated. At or below -120 the gate is off.
    static inline volatile float quietBinFloorDb = -120.0f;
    // 1 propagates phase from spectral peaks (locked); 0 per bin (unlocked).
    static inline int peakLocking = 1;

    // 0 is off and 100 resets phases on every grain.
    static inline volatile int transientPercent = 0;
    // Trigger, as a fraction of grain energy, at 0% is this many percent.
    static inline volatile float transientTriggerMaxPercent = 30.0f;
    // The trigger is max * (1 - percent / 100) ^ curve.
    static inline volatile float transientTriggerCurve = 2.0f;
    // Adaptive floor: percent of the decaying reference energy, and how long
    // the reference remembers a loud grain.
    static inline volatile float transientFloorPercent = 0.01f;
    static inline volatile float transientMemoryMs = 530.0f;

    // Smooth-mode Start/Length changes smaller than this percent of the
    // region are ignored.
    static inline volatile float windowHoldPercent = 0.05f;
    static inline volatile float loopFadeMs = 25.0f;
    static inline volatile float startLengthSmoothMs = 5.0f;
    static inline volatile float jumpFadeMs = 5.0f;

    // Only these FFT/hop pairs are valid; anything else is rejected.
    static bool SetFft(int fft, int hop)
    {
        const bool fftOk = fft == 512 || fft == 1024
                        || (fft == 2048 && maxFftSize >= 2048);
        const bool hopOk = hop == 128 || hop == 256 || hop == 512;
        if (!fftOk || !hopOk || fft / hop < 4)
            return false;
        fftSize = fft;
        hopSize = hop;
        return true;
    }

    static float Clamp(float value, float low, float high)
    {
        return value < low ? low : value > high ? high : value;
    }

    static float TransientThreshold(int percent)
    {
        const float remaining = 1.0f - static_cast<float>(percent) / 100.0f;
        return transientTriggerMaxPercent * 0.01f
             * std::pow(remaining, transientTriggerCurve);
    }

    // Per-grain decay of the adaptive reference energy.
    static float TransientDecay(int hop)
    {
        const float seconds = Clamp(transientMemoryMs, 1.0f, 60000.0f) * 0.001f;
        return std::exp(-static_cast<float>(hop) / (sampleRate * seconds));
    }

    static float Samples(float milliseconds)
    {
        return std::fmax(1.0f, milliseconds * 0.001f * sampleRate);
    }
    static float LoopFadeSamples() { return Samples(loopFadeMs); }
    static float StartLengthSmoothSamples() { return Samples(startLengthSmoothMs); }
    static float JumpFadeSamples() { return Samples(jumpFadeMs); }
};
}
