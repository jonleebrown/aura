#pragma once

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>

namespace aurora
{
namespace dsp
{
struct GranularConfig
{
    float grainDurationMs = 60.0f;
    float grainDurationVariationPercent = 0.0f;
    float positionSpreadMs = 0.0f;
    float grainAlignmentMs = 0.0f;
    float pitchSpreadSemitones = 0.0f;
    float stereoSpreadPercent = 0.0f;
    float grainVolumeSpreadPercent = 0.0f;
    float overlap = 2.0f;
    int interpolation = 0;
    int windowShape = 0;
    float minFrequencyHz = 0.0f;
    float maxFrequencyHz = 0.0f;

    bool IsValid() const
    {
        return std::isfinite(grainDurationMs) && grainDurationMs >= 2.0f
            && grainDurationMs <= 1000.0f
            && std::isfinite(grainDurationVariationPercent)
            && grainDurationVariationPercent >= 0.0f
            && grainDurationVariationPercent <= 100.0f
            && std::isfinite(positionSpreadMs) && positionSpreadMs >= 0.0f
            && positionSpreadMs <= 250.0f
            && std::isfinite(grainAlignmentMs) && grainAlignmentMs >= 0.0f
            && grainAlignmentMs <= 10.0f
            && std::isfinite(pitchSpreadSemitones) && pitchSpreadSemitones >= 0.0f
            && pitchSpreadSemitones <= 12.0f
            && std::isfinite(stereoSpreadPercent) && stereoSpreadPercent >= 0.0f
            && stereoSpreadPercent <= 100.0f
            && std::isfinite(grainVolumeSpreadPercent)
            && grainVolumeSpreadPercent >= 0.0f && grainVolumeSpreadPercent <= 100.0f
            && std::isfinite(overlap) && overlap >= 0.05f && overlap <= 3.0f
            && interpolation >= 0 && interpolation <= 2
            && windowShape >= 0 && windowShape <= 7
            && std::isfinite(minFrequencyHz)
            && minFrequencyHz >= 0.0f && minFrequencyHz < 24000.0f
            && std::isfinite(maxFrequencyHz)
            && maxFrequencyHz >= 0.0f && maxFrequencyHz < 24000.0f
            && (minFrequencyHz == 0.0f || maxFrequencyHz == 0.0f
                || minFrequencyHz < maxFrequencyHz);
    }

    // Accept a single JSON object with a "settings" object of numeric values.
    bool Parse(const char* text)
    {
        if (text == nullptr)
            return false;
        GranularConfig parsed;
        const char* cursor = text;
        if (!Consume(cursor, '{') || !Key(cursor, "settings")
            || !Consume(cursor, ':') || !Consume(cursor, '{'))
            return false;
        unsigned seen = 0;
        SkipSpace(cursor);
        while (*cursor != '}')
        {
            unsigned bit = 0;
            if (Key(cursor, "grain-duration-ms"))
                bit = 1;
            else if (Key(cursor, "overlap"))
                bit = 2;
            else if (Key(cursor, "interpolation"))
                bit = 4;
            else if (Key(cursor, "window-shape"))
                bit = 8;
            else if (Key(cursor, "min-frequency-hz"))
                bit = 16;
            else if (Key(cursor, "max-frequency-hz"))
                bit = 32;
            else if (Key(cursor, "grain-duration-variation-percent"))
                bit = 64;
            else if (Key(cursor, "position-spread-ms"))
                bit = 128;
            else if (Key(cursor, "grain-alignment-ms"))
                bit = 256;
            else if (Key(cursor, "pitch-spread-semitones"))
                bit = 512;
            else if (Key(cursor, "stereo-spread-percent"))
                bit = 1024;
            else if (Key(cursor, "grain-volume-spread-percent"))
                bit = 2048;
            else
                return false;
            if ((seen & bit) || !Consume(cursor, ':'))
                return false;
            seen |= bit;
            float value = 0.0f;
            if (!Number(cursor, value))
                return false;
            if (bit == 1)
                parsed.grainDurationMs = value;
            else if (bit == 2)
                parsed.overlap = value;
            else if (bit == 4)
            {
                if (value != 0.0f && value != 1.0f && value != 2.0f)
                    return false;
                parsed.interpolation = static_cast<int>(value);
            }
            else if (bit == 8)
            {
                if (value < 0.0f || value > 7.0f || value != std::floor(value))
                    return false;
                parsed.windowShape = static_cast<int>(value);
            }
            else if (bit == 16)
                parsed.minFrequencyHz = value;
            else if (bit == 32)
                parsed.maxFrequencyHz = value;
            else if (bit == 64)
                parsed.grainDurationVariationPercent = value;
            else if (bit == 128)
                parsed.positionSpreadMs = value;
            else if (bit == 256)
                parsed.grainAlignmentMs = value;
            else if (bit == 512)
                parsed.pitchSpreadSemitones = value;
            else if (bit == 1024)
                parsed.stereoSpreadPercent = value;
            else
                parsed.grainVolumeSpreadPercent = value;
            SkipSpace(cursor);
            if (*cursor != ',')
                break;
            ++cursor;
            SkipSpace(cursor);
            if (*cursor == '}')
                return false;
        }
        if (!Consume(cursor, '}') || !Consume(cursor, '}'))
            return false;
        SkipSpace(cursor);
        if (*cursor != '\0' || !parsed.IsValid())
            return false;
        *this = parsed;
        return true;
    }

  private:
    static void SkipSpace(const char*& p)
    {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            ++p;
    }

    static bool Consume(const char*& p, char c)
    {
        SkipSpace(p);
        if (*p != c)
            return false;
        ++p;
        return true;
    }

    static bool Key(const char*& p, const char* key)
    {
        SkipSpace(p);
        if (*p != '"')
            return false;
        const std::size_t length = std::strlen(key);
        if (std::strncmp(p + 1, key, length) != 0
            || p[1 + length] != '"')
            return false;
        p += length + 2;
        return true;
    }

    static bool Digit(char c) { return c >= '0' && c <= '9'; }

    static bool Number(const char*& p, float& value)
    {
        SkipSpace(p);
        const char* start = p;
        if (*p == '-')
            ++p;
        if (*p == '0')
            ++p;
        else
        {
            if (*p < '1' || *p > '9')
                return false;
            while (Digit(*p))
                ++p;
        }
        if (*p == '.')
        {
            ++p;
            if (!Digit(*p))
                return false;
            while (Digit(*p))
                ++p;
        }
        if (*p == 'e' || *p == 'E')
        {
            ++p;
            if (*p == '+' || *p == '-')
                ++p;
            if (!Digit(*p))
                return false;
            while (Digit(*p))
                ++p;
        }
        char* end = nullptr;
        value = std::strtof(start, &end);
        return end == p && std::isfinite(value);
    }
};
}
}
