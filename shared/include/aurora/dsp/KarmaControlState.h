#pragma once

#include "aurora/dsp/GranularConfig.h"

#include <cmath>
#include <cstddef>

namespace aurora
{
namespace dsp
{
class KarmaControlState
{
  public:
    enum class Mode
    {
        Left,
        Right,
        Both,
        LeftOptions,
        RightOptions
    };

    enum class WindowUpdateMode
    {
        Smooth,
        Jump
    };

    enum class BlurSpeedMode
    {
        Continuous,
        Quantized
    };

    enum Control : std::size_t
    {
        Warp,
        Time,
        Blur,
        Reflect,
        Atmosphere,
        Mix,
        ControlCount
    };

    struct Channel
    {
        float controls[ControlCount]{};
        float pan = 0.0f;
        float crushMix = 1.0f;
        float glitchDuration = 0.5f;
        float inputRecordLevel = 0.8f;
        float grainDurationMs = 60.0f;
        float grainDurationVariationPercent = 0.0f;
        float positionSpreadMs = 0.0f;
        float grainAlignmentMs = 0.0f;
        float grainOverlap = 2.0f;
        int grainInterpolation = 0;
        float pitchSpreadSemitones = 0.0f;
        float stereoSpreadPercent = 0.0f;
        float grainVolumeSpreadPercent = 0.0f;
        int grainWindowShape = 0;
        float minFrequencyHz = 0.0f;
        float maxFrequencyHz = 0.0f;
    };

    static float MapTimeRatio(float control)
    {
        control = Clamp(control);
        return control * control;
    }

    static float MapGranularLengthFrames(float control, std::size_t regionFrames,
                                         std::size_t sampleRate)
    {
        const float region = static_cast<float>(regionFrames);
        const float minimum = std::fmin(region, static_cast<float>(sampleRate) * 0.005f);
        return minimum + (region - minimum) * MapTimeRatio(control);
    }

    static float MapDegradeAmount(float control)
    {
        constexpr float offThreshold = 0.02f;
        control = Clamp(control);
        return control <= offThreshold
             ? 0.0f
             : (control - offThreshold) / (1.0f - offThreshold);
    }

    static float MapMix(float control)
    {
        control = Clamp(control);
        constexpr float endpointRange = 0.01f;
        if (control <= endpointRange)
            return 0.0f;
        if (control >= 1.0f - endpointRange)
            return 1.0f;
        return (control - endpointRange) / (1.0f - 2.0f * endpointRange);
    }

    static float MapBlurSpeed(float control)
    {
        control = Clamp(control);
        return (control - 0.5f) * 4.0f;
    }

    static float MapGranularSpeed(float control)
    {
        constexpr float detentStart = 0.805f;
        constexpr float detentEnd = 0.855f;
        control = Clamp(control);
        if (control <= 0.5f)
            return MapBlurSpeed(control) * 2.0f;
        if (control < detentStart)
            return (control - 0.5f) / (detentStart - 0.5f);
        if (control <= detentEnd)
            return 1.0f;
        return 1.0f + 3.0f * (control - detentEnd) / (1.0f - detentEnd);
    }

    static float MapGranularLevel(float control)
    {
        return Clamp(control) * 2.0f;
    }

    static float MapGrainDuration(float control)
    {
        return 2.0f * std::pow(500.0f, Clamp(control));
    }

    static float GrainDurationPickup(float durationMs)
    {
        return Clamp(std::log(durationMs / 2.0f) / std::log(500.0f));
    }

    static float MapGrainOverlap(float control)
    {
        control = Clamp(control);
        return control <= 0.5f ? 0.05f + 0.4f * control
                               : 0.25f + 5.5f * (control - 0.5f);
    }

    static float GrainOverlapPickup(float overlap)
    {
        return overlap <= 0.25f ? (overlap - 0.05f) / 0.4f
                                : 0.5f + (overlap - 0.25f) / 5.5f;
    }

    static float MapGrainFrequency(float control, bool highPass)
    {
        constexpr float endpoint = 0.01f;
        control = Clamp(control);
        if ((highPass && control < endpoint)
            || (!highPass && control > 1.0f - endpoint))
            return 0.0f;
        const float position = Clamp((control - endpoint) / (1.0f - 2.0f * endpoint));
        return 20.0f * std::pow(1000.0f, position);
    }

    static float GrainFrequencyPickup(float frequency, bool highPass)
    {
        constexpr float endpoint = 0.01f;
        if (frequency == 0.0f)
            return highPass ? 0.005f : 0.995f;
        return endpoint + (1.0f - 2.0f * endpoint)
                        * Clamp(std::log(frequency / 20.0f) / std::log(1000.0f));
    }

    static float MapGranularPitchRatio(float control)
    {
        constexpr float detent = 0.02f;
        const float offset = Clamp(control) - 0.5f;
        const float magnitude = std::fabs(offset);
        if (magnitude <= detent)
            return 1.0f;
        const float semitones = 36.0f * (magnitude - detent) / (0.5f - detent)
                              * (offset < 0.0f ? -1.0f : 1.0f);
        return std::pow(2.0f, semitones / 12.0f);
    }

    static float MapQuantizedBlurSpeed(float control)
    {
        static const float speeds[] = {
            -2.0f, -1.5f, -1.25f, -1.0f, -0.5f, -0.25f, 0.01f,
             0.25f, 0.5f, 1.0f, 1.25f, 1.5f, 2.0f};
        const float scaled = Clamp(control) * 12.0f;
        const auto index = static_cast<std::size_t>(std::floor(scaled + 0.5f));
        return speeds[index > 12 ? 12 : index];
    }

    void Initialize(const float (&inputs)[ControlCount])
    {
        for (std::size_t control = 0; control < ControlCount; ++control)
        {
            channels_[0].controls[control] = Clamp(inputs[control]);
            channels_[1].controls[control] = Clamp(inputs[control]);
            lrLatch_[control] = Clamp(inputs[control]);
        }
        channels_[0].pan = 0.0f;
        channels_[1].pan = 1.0f;
        mode_ = Mode::Both;
        initialized_ = true;
        SaveCombinedBase();
    }

    void Update(const float (&inputs)[ControlCount],
                bool shiftHeld,
                float blurKnobValue = -1.0f,
                float mixKnobValue = -1.0f)
    {
        shiftActionTriggeredThisUpdate_ = false;
        const float physicalBlur = blurKnobValue < 0.0f
                                ? Clamp(inputs[Blur])
                                : Clamp(blurKnobValue);
        const float physicalMix = mixKnobValue < 0.0f
                               ? Clamp(inputs[Mix]) : Clamp(mixKnobValue);
        if (!initialized_)
        {
            Initialize(inputs);
            return;
        }

        if (IsOptionsScreen())
        {
            const std::size_t channel = mode_ == Mode::LeftOptions ? 0 : 1;
            if (shiftHeld && !shiftWasHeld_)
                for (std::size_t control = 0; control < ControlCount; ++control)
                    shiftLatch_[control] = Clamp(inputs[control]);
            if (shiftHeld)
                for (std::size_t control = 0; control < ControlCount; ++control)
                    if (std::fabs(Clamp(inputs[control]) - shiftLatch_[control]) > 0.02f)
                        shiftActionTriggeredThisUpdate_ = true;
            if (shiftHeld != optionShiftHeld_)
            {
                optionWarpPickup_ = true;
                optionWarpPrevious_ = Clamp(inputs[Warp]);
                optionBlurPickup_ = true;
                optionBlurPrevious_ = Clamp(inputs[Blur]);
                optionMixPickup_ = true;
                optionMixPrevious_ = Clamp(inputs[Mix]);
                optionTimePickup_ = true;
                optionTimePrevious_ = Clamp(inputs[Time]);
                optionReflectPickup_ = true;
                optionReflectPrevious_ = Clamp(inputs[Reflect]);
                optionAtmospherePickup_ = true;
                optionAtmospherePrevious_ = Clamp(inputs[Atmosphere]);
                optionAtmosphereApplied_ = -1.0f;
                optionShiftHeld_ = shiftHeld;
            }
            const float current = Clamp(inputs[Warp]);
            const float target = shiftHeld
                               ? channels_[channel].grainDurationVariationPercent / 100.0f
                               : GrainDurationPickup(channels_[channel].grainDurationMs);
            if (optionWarpPickup_
                && CrossesPickup(optionWarpPrevious_, current, target))
                optionWarpPickup_ = false;
            optionWarpPrevious_ = current;
            if (!optionWarpPickup_
                && (!shiftHeld || std::fabs(current - shiftLatch_[Warp]) > 0.02f))
            {
                if (shiftHeld)
                    channels_[channel].grainDurationVariationPercent = current * 100.0f;
                else
                    channels_[channel].grainDurationMs = MapGrainDuration(current);
            }
            const float blur = Clamp(inputs[Blur]);
            const float blurTarget = shiftHeld
                                   ? channels_[channel].grainAlignmentMs / 10.0f
                                   : channels_[channel].positionSpreadMs / 250.0f;
            if (optionBlurPickup_
                && CrossesPickup(optionBlurPrevious_, blur, blurTarget))
                optionBlurPickup_ = false;
            optionBlurPrevious_ = blur;
            if (!optionBlurPickup_
                && (!shiftHeld || std::fabs(blur - shiftLatch_[Blur]) > 0.02f))
            {
                if (shiftHeld)
                    channels_[channel].grainAlignmentMs = blur * 10.0f;
                else
                    channels_[channel].positionSpreadMs = blur * 250.0f;
            }
            const float mix = Clamp(inputs[Mix]);
            const float mixTarget = shiftHeld
                                  ? (channels_[channel].grainInterpolation == 1 ? 1.0f / 6.0f
                                     : channels_[channel].grainInterpolation == 0 ? 0.5f
                                     : 5.0f / 6.0f)
                                  : GrainOverlapPickup(channels_[channel].grainOverlap);
            if (optionMixPickup_
                && CrossesPickup(optionMixPrevious_, mix, mixTarget))
                optionMixPickup_ = false;
            optionMixPrevious_ = mix;
            if (!optionMixPickup_
                && (!shiftHeld || std::fabs(mix - shiftLatch_[Mix]) > 0.02f))
            {
                if (!shiftHeld)
                    channels_[channel].grainOverlap = MapGrainOverlap(mix);
                else
                {
                    int& interpolation = channels_[channel].grainInterpolation;
                    if (mix < 1.0f / 3.0f - 0.03f)
                        interpolation = 1;
                    else if (mix > 2.0f / 3.0f + 0.03f)
                        interpolation = 2;
                    else if ((interpolation == 1 && mix > 1.0f / 3.0f + 0.03f)
                             || (interpolation == 2 && mix < 2.0f / 3.0f - 0.03f))
                        interpolation = 0;
                }
            }
            const float time = Clamp(inputs[Time]);
            const float timeTarget = shiftHeld
                                   ? channels_[channel].stereoSpreadPercent / 100.0f
                                   : channels_[channel].pitchSpreadSemitones / 12.0f;
            if (optionTimePickup_
                && CrossesPickup(optionTimePrevious_, time, timeTarget))
                optionTimePickup_ = false;
            optionTimePrevious_ = time;
            if (!optionTimePickup_
                && (!shiftHeld || std::fabs(time - shiftLatch_[Time]) > 0.02f))
            {
                if (shiftHeld)
                    channels_[channel].stereoSpreadPercent = time * 100.0f;
                else
                    channels_[channel].pitchSpreadSemitones = time * 12.0f;
            }
            const float reflect = Clamp(inputs[Reflect]);
            const float reflectTarget = shiftHeld
                                      ? (static_cast<float>(channels_[channel].grainWindowShape)
                                         + 0.5f) / 8.0f
                                      : channels_[channel].grainVolumeSpreadPercent / 100.0f;
            if (optionReflectPickup_
                && CrossesPickup(optionReflectPrevious_, reflect, reflectTarget))
                optionReflectPickup_ = false;
            optionReflectPrevious_ = reflect;
            if (!optionReflectPickup_
                && (!shiftHeld || std::fabs(reflect - shiftLatch_[Reflect]) > 0.02f))
            {
                if (!shiftHeld)
                    channels_[channel].grainVolumeSpreadPercent = reflect * 100.0f;
                else
                {
                    int& shape = channels_[channel].grainWindowShape;
                    constexpr float deadband = 0.01f;
                    while (shape < 7 && reflect > (shape + 1) / 8.0f + deadband)
                        ++shape;
                    while (shape > 0 && reflect < shape / 8.0f - deadband)
                        --shape;
                }
            }
            const float atmosphere = Clamp(inputs[Atmosphere]);
            auto& options = channels_[channel];
            const float frequencyTarget = optionAtmospherePickup_
                ? GrainFrequencyPickup(shiftHeld ? options.minFrequencyHz
                                                 : options.maxFrequencyHz, shiftHeld)
                : 0.0f;
            if (optionAtmospherePickup_
                && CrossesPickup(optionAtmospherePrevious_, atmosphere, frequencyTarget))
                optionAtmospherePickup_ = false;
            optionAtmospherePrevious_ = atmosphere;
            if (!optionAtmospherePickup_
                && atmosphere != optionAtmosphereApplied_
                && (!shiftHeld || std::fabs(atmosphere - shiftLatch_[Atmosphere]) > 0.02f))
            {
                optionAtmosphereApplied_ = atmosphere;
                float frequency = MapGrainFrequency(atmosphere, shiftHeld);
                if (shiftHeld)
                {
                    if (frequency > 0.0f && options.maxFrequencyHz > 0.0f
                        && frequency >= options.maxFrequencyHz)
                    {
                        frequency = std::nextafter(options.maxFrequencyHz, 0.0f);
                        if (frequency == 0.0f)
                            frequency = options.minFrequencyHz;
                    }
                    options.minFrequencyHz = frequency;
                }
                else
                {
                    if (frequency > 0.0f && options.minFrequencyHz > 0.0f
                        && frequency <= options.minFrequencyHz)
                    {
                        frequency = std::nextafter(options.minFrequencyHz, 24000.0f);
                        if (frequency >= 24000.0f)
                            frequency = options.maxFrequencyHz;
                    }
                    options.maxFrequencyHz = frequency;
                }
            }
            shiftWasHeld_ = shiftHeld;
            return;
        }

        if (shiftHeld && !shiftWasHeld_)
        {
            shiftBase_[0] = channels_[0];
            shiftBase_[1] = channels_[1];
            shiftWindowModeToggled_ = false;
            shiftBlurSpeedModeToggled_ = false;
            shiftBlurKnobAnchor_ = physicalBlur;
            shiftMixKnobAnchor_ = physicalMix;
            shiftedRecordLevel_ = false;
            for (std::size_t control = 0; control < ControlCount; ++control)
                shiftLatch_[control] = Clamp(inputs[control]);
            if (granularControlsEnabled_)
            {
                for (std::size_t channel = 0; channel < 2; ++channel)
                    recordPickupPending_[channel] = true;
                recordPickupPrevious_ = Clamp(inputs[Mix]);
            }
        }
        if (!shiftHeld && shiftWasHeld_ && granularControlsEnabled_)
        {
            for (std::size_t control = 0; control < ControlCount; ++control)
                if ((control == Mix && shiftedRecordLevel_)
                    || std::fabs(Clamp(inputs[control]) - shiftLatch_[control]) > 0.02f)
                {
                    for (std::size_t channel = 0; channel < 2; ++channel)
                        if (IsChannelActive(channel))
                            playbackPickupPending_[channel][control] = true;
                    playbackPickupPrevious_[control] = Clamp(inputs[control]);
                }
        }
        shiftWasHeld_ = shiftHeld;

        if (granularControlsEnabled_ && shiftHeld)
        {
            if (std::fabs(physicalMix - shiftMixKnobAnchor_) > 0.02f
                || std::fabs(Clamp(inputs[Mix]) - shiftLatch_[Mix]) > 0.02f)
                shiftedRecordLevel_ = true;
            const float current = Clamp(inputs[Mix]);
            for (std::size_t channel = 0; channel < 2; ++channel)
                if (IsChannelActive(channel))
                {
                    const float level = channels_[channel].inputRecordLevel;
                    const float target = level <= 0.0f ? 0.0f
                                       : level >= 1.0f ? 1.0f
                                       : 0.01f + level * 0.98f;
                    if (recordPickupPending_[channel]
                        && ApproachesPickup(recordPickupPrevious_, current, target))
                        recordPickupPending_[channel] = false;
                    if (shiftedRecordLevel_ && !recordPickupPending_[channel])
                        channels_[channel].inputRecordLevel = MapMix(current);
                }
            if (shiftedRecordLevel_)
            {
                shiftActionTriggeredThisUpdate_ = true;
            }
            recordPickupPrevious_ = current;
        }

        if (shiftHeld && !shiftWindowModeToggled_
            && (std::fabs(Clamp(inputs[Warp]) - shiftLatch_[Warp]) > 0.02f
                || std::fabs(Clamp(inputs[Time]) - shiftLatch_[Time]) > 0.02f))
        {
            windowUpdateMode_ = windowUpdateMode_ == WindowUpdateMode::Smooth
                              ? WindowUpdateMode::Jump
                              : WindowUpdateMode::Smooth;
            shiftWindowModeToggled_ = true;
            shiftActionTriggeredThisUpdate_ = true;
        }

        if (shiftHeld && !shiftBlurSpeedModeToggled_
            && std::fabs(physicalBlur - shiftBlurKnobAnchor_) > 0.02f)
        {
            blurSpeedMode_ = blurSpeedMode_ == BlurSpeedMode::Continuous
                           ? BlurSpeedMode::Quantized
                           : BlurSpeedMode::Continuous;
            shiftBlurSpeedModeToggled_ = true;
            shiftActionTriggeredThisUpdate_ = true;
        }

        if (granularControlsEnabled_)
        {
            for (std::size_t control = 0; control < ControlCount; ++control)
            {
                const float current = Clamp(inputs[control]);
                if (!shiftHeld)
                    for (std::size_t channel = 0; channel < 2; ++channel)
                    {
                        if (!IsChannelActive(channel))
                            continue;
                        if (playbackPickupPending_[channel][control]
                            && ApproachesPickup(playbackPickupPrevious_[control], current,
                                                channels_[channel].controls[control]))
                            playbackPickupPending_[channel][control] = false;
                        if (!playbackPickupPending_[channel][control])
                            channels_[channel].controls[control] = current;
                    }
                playbackPickupPrevious_[control] = current;
            }
            return;
        }

        if (mode_ == Mode::Both)
        {
            for (std::size_t control = 0; control < ControlCount; ++control)
            {
                if (shiftHeld && IsShiftActionControl(control))
                    continue;
                else if (shiftHeld && IsSecondary(control))
                    ApplySecondary(control,
                                   Clamp(inputs[control]) - shiftLatch_[control],
                                   Clamp(inputs[control]));
                else
                {
                    for (std::size_t channel = 0; channel < 2; ++channel)
                        channels_[channel].controls[control] =
                            Clamp(combinedBase_[channel].controls[control]
                                  + Clamp(inputs[control]) - lrLatch_[control]);
                }
            }
        }
        else
        {
            const std::size_t channel = mode_ == Mode::Left ? 0 : 1;
            for (std::size_t control = 0; control < ControlCount; ++control)
            {
                if (shiftHeld && IsShiftActionControl(control))
                    continue;
                else if (shiftHeld && IsSecondary(control))
                    ApplySecondaryToChannel(channel,
                                            control,
                                            Clamp(inputs[control])
                                                - shiftLatch_[control],
                                            Clamp(inputs[control]));
                else
                    channels_[channel].controls[control] = Clamp(inputs[control]);
            }
        }
    }

    void CycleMode(const float (&inputs)[ControlCount])
    {
        if (mode_ == Mode::Both)
        {
            mode_ = Mode::Left;
        }
        else if (mode_ == Mode::Left)
            mode_ = Mode::Right;
        else if (granularControlsEnabled_ && mode_ == Mode::Right)
        {
            mode_ = Mode::LeftOptions;
            optionWarpPickup_ = true;
            optionWarpPrevious_ = Clamp(inputs[Warp]);
            optionBlurPickup_ = true;
            optionBlurPrevious_ = Clamp(inputs[Blur]);
            optionMixPickup_ = true;
            optionMixPrevious_ = Clamp(inputs[Mix]);
            optionTimePickup_ = true;
            optionTimePrevious_ = Clamp(inputs[Time]);
            optionReflectPickup_ = true;
            optionReflectPrevious_ = Clamp(inputs[Reflect]);
            optionAtmospherePickup_ = true;
            optionAtmospherePrevious_ = Clamp(inputs[Atmosphere]);
            optionAtmosphereApplied_ = -1.0f;
            optionShiftHeld_ = false;
        }
        else if (mode_ == Mode::LeftOptions)
        {
            mode_ = Mode::RightOptions;
            optionWarpPickup_ = true;
            optionWarpPrevious_ = Clamp(inputs[Warp]);
            optionBlurPickup_ = true;
            optionBlurPrevious_ = Clamp(inputs[Blur]);
            optionMixPickup_ = true;
            optionMixPrevious_ = Clamp(inputs[Mix]);
            optionTimePickup_ = true;
            optionTimePrevious_ = Clamp(inputs[Time]);
            optionReflectPickup_ = true;
            optionReflectPrevious_ = Clamp(inputs[Reflect]);
            optionAtmospherePickup_ = true;
            optionAtmospherePrevious_ = Clamp(inputs[Atmosphere]);
            optionAtmosphereApplied_ = -1.0f;
            optionShiftHeld_ = false;
        }
        else
        {
            mode_ = Mode::Both;
            SaveCombinedBase();
            for (std::size_t control = 0; control < ControlCount; ++control)
                lrLatch_[control] = Clamp(inputs[control]);
        }
        if (granularControlsEnabled_ && !IsOptionsScreen())
            for (std::size_t control = 0; control < ControlCount; ++control)
            {
                playbackPickupPrevious_[control] = Clamp(inputs[control]);
                for (std::size_t channel = 0; channel < 2; ++channel)
                    if (IsChannelActive(channel))
                        playbackPickupPending_[channel][control] = true;
            }
    }

    Mode GetMode() const { return mode_; }
    bool IsOptionsScreen() const
    {
        return mode_ == Mode::LeftOptions || mode_ == Mode::RightOptions;
    }
    WindowUpdateMode GetWindowUpdateMode() const { return windowUpdateMode_; }
    BlurSpeedMode GetBlurSpeedMode() const { return blurSpeedMode_; }
    bool ShiftActionTriggeredThisUpdate() const
    {
        return shiftActionTriggeredThisUpdate_;
    }
    void SetGranularControlsEnabled(bool enabled)
    {
        granularControlsEnabled_ = enabled;
    }
    void SetGranularDefaults(const GranularConfig& config)
    {
        for (auto& channel : channels_)
        {
            channel.grainDurationMs = config.grainDurationMs;
            channel.grainDurationVariationPercent = config.grainDurationVariationPercent;
            channel.positionSpreadMs = config.positionSpreadMs;
            channel.grainAlignmentMs = config.grainAlignmentMs;
            channel.grainOverlap = config.overlap;
            channel.grainInterpolation = config.interpolation;
            channel.pitchSpreadSemitones = config.pitchSpreadSemitones;
            channel.stereoSpreadPercent = config.stereoSpreadPercent;
            channel.grainVolumeSpreadPercent = config.grainVolumeSpreadPercent;
            channel.grainWindowShape = config.windowShape;
            channel.minFrequencyHz = config.minFrequencyHz;
            channel.maxFrequencyHz = config.maxFrequencyHz;
        }
    }
    bool IsChannelActive(std::size_t channel) const
    {
        return channel == 0 ? mode_ == Mode::Left || mode_ == Mode::Both
                            : channel == 1
                                  && (mode_ == Mode::Right || mode_ == Mode::Both);
    }

    const Channel& GetChannel(std::size_t index) const { return channels_[index]; }

  private:
    static float Clamp(float value)
    {
        return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    }

    static bool CrossesPickup(float previous, float current, float target)
    {
        return current == target || previous == target
            || (previous < target && current >= target)
            || (previous > target && current <= target)
            || (target == 0.0f && current <= 0.01f && current < previous)
            || (target == 1.0f && current >= 0.99f && current > previous);
    }

    static bool ApproachesPickup(float previous, float current, float target)
    {
        return CrossesPickup(previous, current, target)
            || (std::fabs(current - target) <= 0.01f
                && std::fabs(current - target) < std::fabs(previous - target));
    }

    static bool IsSecondary(std::size_t control)
    {
        return control == Reflect || control == Atmosphere || control == Mix;
    }

    static bool IsShiftActionControl(std::size_t control)
    {
        return control == Warp || control == Time || control == Blur;
    }

    void SaveCombinedBase()
    {
        combinedBase_[0] = channels_[0];
        combinedBase_[1] = channels_[1];
    }

    void ApplySecondary(std::size_t control,
                        float delta,
                        float physicalValue)
    {
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            auto& target = channels_[channel];
            const auto& base = shiftBase_[channel];
            if (control == Reflect)
            {
                if (std::fabs(delta) > 0.02f)
                {
                    target.crushMix = physicalValue;
                    shiftActionTriggeredThisUpdate_ = true;
                }
            }
            else if (control == Atmosphere)
            {
                if (std::fabs(delta) > 0.02f)
                {
                    target.glitchDuration = physicalValue;
                    shiftActionTriggeredThisUpdate_ = true;
                }
            }
            else
            {
                target.pan = Clamp(base.pan + delta);
                if (std::fabs(delta) > 0.02f)
                    shiftActionTriggeredThisUpdate_ = true;
            }
        }
    }

    void ApplySecondaryToChannel(std::size_t channel,
                                 std::size_t control,
                                 float delta,
                                 float physicalValue)
    {
        auto& target = channels_[channel];
        const auto& base = shiftBase_[channel];
        if (control == Reflect)
        {
            if (std::fabs(delta) > 0.02f)
            {
                target.crushMix = physicalValue;
                shiftActionTriggeredThisUpdate_ = true;
            }
        }
        else if (control == Atmosphere)
        {
            if (std::fabs(delta) > 0.02f)
            {
                target.glitchDuration = physicalValue;
                shiftActionTriggeredThisUpdate_ = true;
            }
        }
        else
        {
            target.pan = Clamp(base.pan + delta);
            if (std::fabs(delta) > 0.02f)
                shiftActionTriggeredThisUpdate_ = true;
        }
    }

    Channel channels_[2]{};
    Channel combinedBase_[2]{};
    Channel shiftBase_[2]{};
    float lrLatch_[ControlCount]{};
    float shiftLatch_[ControlCount]{};
    Mode mode_ = Mode::Both;
    bool initialized_ = false;
    bool shiftWasHeld_ = false;
    bool shiftActionTriggeredThisUpdate_ = false;
    bool shiftWindowModeToggled_ = false;
    WindowUpdateMode windowUpdateMode_ = WindowUpdateMode::Smooth;
    bool shiftBlurSpeedModeToggled_ = false;
    bool granularControlsEnabled_ = false;
    BlurSpeedMode blurSpeedMode_ = BlurSpeedMode::Continuous;
    float shiftBlurKnobAnchor_ = 0.0f;
    float shiftMixKnobAnchor_ = 0.0f;
    bool shiftedRecordLevel_ = false;
    bool optionWarpPickup_ = true;
    bool optionShiftHeld_ = false;
    float optionWarpPrevious_ = 0.0f;
    bool optionBlurPickup_ = true;
    float optionBlurPrevious_ = 0.0f;
    bool optionMixPickup_ = true;
    float optionMixPrevious_ = 0.0f;
    bool optionTimePickup_ = true;
    float optionTimePrevious_ = 0.0f;
    bool optionReflectPickup_ = true;
    float optionReflectPrevious_ = 0.0f;
    bool optionAtmospherePickup_ = true;
    float optionAtmospherePrevious_ = 0.0f;
    float optionAtmosphereApplied_ = -1.0f;
    bool playbackPickupPending_[2][ControlCount]{};
    float playbackPickupPrevious_[ControlCount]{};
    bool recordPickupPending_[2]{};
    float recordPickupPrevious_ = 0.0f;
};
}
}
