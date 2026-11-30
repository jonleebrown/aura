#pragma once

#include "aurora/dsp/KarmaTuning.h"

#include <cmath>
#include <cstddef>
#include <cstring>

namespace aurora::dsp
{
// Optional settings read from a small JSON file on the USB drive at boot. The
// parser is a tolerant key scanner, not a general JSON parser: it looks for
// each known key and reads the number that follows its colon. Unknown keys and
// malformed values are ignored, and out-of-range values are clamped.
struct KarmaConfig
{
    struct Setting
    {
        const char* key;
        double low;
        double high;
        bool present = false;
        double value = 0.0;
    };

    enum Index : std::size_t
    {
        FftSize,
        HopSize,
        PeakPhaseLocking,
        WindowShape,
        Interpolation,
        QuietBinFloorDb,
        TransientResetPercent,
        TransientTriggerMaxPercent,
        TransientTriggerCurve,
        TransientFloorPercent,
        TransientFloorMemoryMs,
        WindowHoldPercent,
        LoopFadeMs,
        StartLengthSmoothMs,
        JumpFadeMs,
        Count
    };

    Setting settings[Count] = {
        {"fft-size", 0, 1000000},
        {"hop-size", 0, 1000000},
        {"peak-phase-locking", 0, 1},
        {"window-shape", 0, 2},
        {"interpolation", 0, 1},
        {"quiet-bin-floor-db", -120, 0},
        {"transient-reset-percent", 0, 100},
        {"transient-trigger-max-percent", 0, 100},
        {"transient-trigger-curve", 0.1, 8},
        {"transient-floor-percent", 0, 100},
        {"transient-floor-memory-ms", 1, 60000},
        {"window-hold-percent", 0, 5},
        {"loop-fade-ms", 0.1, 500},
        {"start-length-smooth-ms", 0.1, 500},
        {"jump-fade-ms", 0.1, 200},
    };

    bool Has(Index index) const { return settings[index].present; }
    double Get(Index index) const { return settings[index].value; }

    // Returns true if any known key was found.
    bool Parse(const char* text, std::size_t length)
    {
        if (text == nullptr)
            return false;
        bool any = false;
        for (Setting& setting : settings)
        {
            double value = 0.0;
            setting.present = FindNumber(text, length, setting.key, value);
            if (!setting.present)
                continue;
            setting.value = value < setting.low ? setting.low
                          : value > setting.high ? setting.high : value;
            any = true;
        }
        return any;
    }

    // Applies found settings to KarmaTuning. Call before looper initialization.
    // An invalid FFT/hop pair is skipped and reported through the return value.
    bool Apply() const
    {
        bool fftValid = true;
        if (Has(FftSize) || Has(HopSize))
        {
            fftValid = KarmaTuning::SetFft(
                Has(FftSize) ? static_cast<int>(Get(FftSize)) : KarmaTuning::fftSize,
                Has(HopSize) ? static_cast<int>(Get(HopSize)) : KarmaTuning::hopSize);
        }
        if (Has(PeakPhaseLocking))
            KarmaTuning::peakLocking = Get(PeakPhaseLocking) >= 0.5 ? 1 : 0;
        if (Has(WindowShape))
            KarmaTuning::windowShape = static_cast<int>(Get(WindowShape) + 0.5);
        if (Has(Interpolation))
            KarmaTuning::interpolation = static_cast<int>(Get(Interpolation) + 0.5);
        if (Has(QuietBinFloorDb))
            KarmaTuning::quietBinFloorDb = static_cast<float>(Get(QuietBinFloorDb));
        if (Has(TransientResetPercent))
            KarmaTuning::transientPercent = static_cast<int>(Get(TransientResetPercent) + 0.5);
        if (Has(TransientTriggerMaxPercent))
            KarmaTuning::transientTriggerMaxPercent = static_cast<float>(Get(TransientTriggerMaxPercent));
        if (Has(TransientTriggerCurve))
            KarmaTuning::transientTriggerCurve = static_cast<float>(Get(TransientTriggerCurve));
        if (Has(TransientFloorPercent))
            KarmaTuning::transientFloorPercent = static_cast<float>(Get(TransientFloorPercent));
        if (Has(TransientFloorMemoryMs))
            KarmaTuning::transientMemoryMs = static_cast<float>(Get(TransientFloorMemoryMs));
        if (Has(WindowHoldPercent))
            KarmaTuning::windowHoldPercent = static_cast<float>(Get(WindowHoldPercent));
        if (Has(LoopFadeMs))
            KarmaTuning::loopFadeMs = static_cast<float>(Get(LoopFadeMs));
        if (Has(StartLengthSmoothMs))
            KarmaTuning::startLengthSmoothMs = static_cast<float>(Get(StartLengthSmoothMs));
        if (Has(JumpFadeMs))
            KarmaTuning::jumpFadeMs = static_cast<float>(Get(JumpFadeMs));
        return fftValid;
    }

  private:
    static bool FindNumber(const char* text, std::size_t length,
                           const char* key, double& value)
    {
        const std::size_t keyLength = std::strlen(key);
        for (std::size_t i = 0; i + keyLength + 2 <= length; ++i)
        {
            if (text[i] != '"' || std::strncmp(text + i + 1, key, keyLength) != 0
                || text[i + 1 + keyLength] != '"')
                continue;
            std::size_t cursor = i + keyLength + 2;
            while (cursor < length && IsSpace(text[cursor]))
                ++cursor;
            if (cursor >= length || text[cursor] != ':')
                continue;
            ++cursor;
            while (cursor < length && IsSpace(text[cursor]))
                ++cursor;
            bool negative = false;
            if (cursor < length && (text[cursor] == '-' || text[cursor] == '+'))
                negative = text[cursor++] == '-';
            if (cursor >= length || !IsDigit(text[cursor]))
                continue;
            double parsed = 0.0;
            while (cursor < length && IsDigit(text[cursor]))
                parsed = std::fmin(parsed * 10.0 + (text[cursor++] - '0'), 1.0e9);
            if (cursor < length && text[cursor] == '.')
            {
                double scale = 0.1;
                ++cursor;
                while (cursor < length && IsDigit(text[cursor]))
                {
                    parsed += (text[cursor++] - '0') * scale;
                    scale *= 0.1;
                }
            }
            value = negative ? -parsed : parsed;
            return true;
        }
        return false;
    }

    static bool IsDigit(char c) { return c >= '0' && c <= '9'; }
    static bool IsSpace(char c)
    {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }
};
}
