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
        BothOptions,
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
        float grainDurationChancePercent = 0.0f;
        float positionSpreadMs = 0.0f;
        float positionSpreadLoopFraction = 0.0f;
        bool positionSpreadUsesLoopFraction = false;
        float positionSpreadChancePercent = 0.0f;
        float grainAlignmentMs = 2.0f;
        bool grainAlignmentEnabled = true;
        float grainOverlap = 2.0f;
        float grainOverlapJitterPercent = 0.0f;
        int grainInterpolation = 0;
        float pitchSpreadSemitones = 12.0f;
        float pitchSpreadChancePercent = 0.0f;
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
        return 5.0f * std::pow(200.0f, Clamp(control));
    }

    static float GrainDurationPickup(float durationMs)
    {
        return Clamp(std::log(durationMs / 5.0f) / std::log(200.0f));
    }

    static float MapGrainOverlap(float control)
    {
        control = Clamp(control);
        return control <= 0.5f ? 0.05f + 0.4f * control
                               : 0.25f + 9.5f * (control - 0.5f);
    }

    static float MapPositionSpreadLoopFraction(float control)
    {
        control = Clamp(control);
        return control * control * control;
    }

    static float GrainOverlapPickup(float overlap)
    {
        return overlap <= 0.25f ? (overlap - 0.05f) / 0.4f
                                : 0.5f + (overlap - 0.25f) / 9.5f;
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
            movementKnob_[control] = movementAnchorKnob_[control] = Clamp(inputs[control]);
            movementCv_[control] = movementAnchorCv_[control] = 0.0f;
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
                float mixKnobValue = -1.0f,
                const float* movementKnobs = nullptr,
                const float* movementCv = nullptr)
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

        separateMovementSources_ = movementKnobs != nullptr && movementCv != nullptr;
        for (std::size_t control = 0; control < ControlCount; ++control)
        {
            movementKnob_[control] = separateMovementSources_
                                   ? movementKnobs[control] : Clamp(inputs[control]);
            movementCv_[control] = separateMovementSources_ ? movementCv[control] : 0.0f;
        }
        if (shiftHeld != shiftWasHeld_)
            ArmMovement();

        if (IsOptionsScreen())
        {
            if (shiftHeld && !shiftWasHeld_)
                for (std::size_t control = 0; control < ControlCount; ++control)
                    shiftLatch_[control] = Clamp(inputs[control]);
            if (shiftHeld)
                for (std::size_t control = 0; control < ControlCount; ++control)
                    if (HasMoved(control))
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
            const bool warpActive = MovementActivated(optionWarpPickup_, HasMoved(Warp));
            const bool blurActive = MovementActivated(optionBlurPickup_, HasMoved(Blur));
            const bool mixActive = MovementActivated(optionMixPickup_, HasMoved(Mix));
            const bool timeActive = MovementActivated(optionTimePickup_, HasMoved(Time));
            const bool reflectActive = MovementActivated(optionReflectPickup_, HasMoved(Reflect));
            const float atmosphere = Clamp(inputs[Atmosphere]);
            const bool atmosphereActive =
                MovementActivated(optionAtmospherePickup_, HasMoved(Atmosphere))
                && atmosphere != optionAtmosphereApplied_;
            if (atmosphereActive)
                optionAtmosphereApplied_ = atmosphere;
            for (std::size_t channel = 0; channel < 2; ++channel)
            {
                if (mode_ != Mode::BothOptions
                    && channel != (mode_ == Mode::LeftOptions ? 0U : 1U))
                    continue;
                auto& options = channels_[channel];
                const float current = Clamp(inputs[Warp]);
                if (warpActive)
                {
                    if (shiftHeld)
                    {
                        options.grainDurationVariationPercent = current * 100.0f;
                        options.grainDurationChancePercent = current * 100.0f;
                    }
                    else
                        options.grainDurationMs = MapGrainDuration(current);
                }
                const float blur = Clamp(inputs[Blur]);
                if (blurActive)
                {
                    if (shiftHeld)
                    {
                        options.positionSpreadLoopFraction = MapPositionSpreadLoopFraction(blur);
                        options.positionSpreadUsesLoopFraction = true;
                    }
                    else
                    {
                        options.positionSpreadChancePercent = blur * 100.0f;
                        if (blur > 0.52f)
                            options.grainAlignmentEnabled = false;
                        else if (blur < 0.48f)
                            options.grainAlignmentEnabled = true;
                        else if (mode_ == Mode::BothOptions && channel == 1)
                            options.grainAlignmentEnabled = channels_[0].grainAlignmentEnabled;
                    }
                }
                const float mix = Clamp(inputs[Mix]);
                if (mixActive)
                {
                    if (!shiftHeld)
                        options.grainOverlap = MapGrainOverlap(mix);
                    else
                        options.grainOverlapJitterPercent = mix * 100.0f;
                }
                const float time = Clamp(inputs[Time]);
                if (timeActive)
                {
                    if (shiftHeld)
                        options.pitchSpreadSemitones = std::floor(time * 36.0f + 0.5f);
                    else
                        options.pitchSpreadChancePercent = time * 100.0f;
                }
                const float reflect = Clamp(inputs[Reflect]);
                if (reflectActive)
                {
                    if (!shiftHeld)
                        options.grainVolumeSpreadPercent = reflect * 100.0f;
                    else
                    {
                        int& shape = options.grainWindowShape;
                        if (mode_ == Mode::BothOptions && channel == 1)
                            shape = channels_[0].grainWindowShape;
                        constexpr float deadband = 0.01f;
                        while (shape < 7 && reflect > (shape + 1) / 8.0f + deadband)
                            ++shape;
                        while (shape > 0 && reflect < shape / 8.0f - deadband)
                            --shape;
                    }
                }
                if (atmosphereActive)
                {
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
        }
        if (!shiftHeld && shiftWasHeld_ && granularControlsEnabled_)
        {
            for (std::size_t control = 0; control < ControlCount; ++control)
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
            if (std::fabs(physicalMix - shiftMixKnobAnchor_) > 0.02f || HasMoved(Mix))
                shiftedRecordLevel_ = true;
            const float current = Clamp(inputs[Mix]);
            for (std::size_t channel = 0; channel < 2; ++channel)
                if (IsChannelActive(channel))
                {
                    if (shiftedRecordLevel_)
                        channels_[channel].inputRecordLevel = MapMix(current);
                }
            if (shiftedRecordLevel_)
            {
                shiftActionTriggeredThisUpdate_ = true;
            }
        }

        if (shiftHeld && !shiftWindowModeToggled_
            && (granularControlsEnabled_
                ? (HasMoved(Warp) || HasMoved(Time))
                : (std::fabs(Clamp(inputs[Warp]) - shiftLatch_[Warp]) > 0.02f
                   || std::fabs(Clamp(inputs[Time]) - shiftLatch_[Time]) > 0.02f)))
        {
            windowUpdateMode_ = windowUpdateMode_ == WindowUpdateMode::Smooth
                              ? WindowUpdateMode::Jump
                              : WindowUpdateMode::Smooth;
            shiftWindowModeToggled_ = true;
            shiftActionTriggeredThisUpdate_ = true;
        }

        if (shiftHeld && !shiftBlurSpeedModeToggled_
            && (granularControlsEnabled_ ? HasMoved(Blur)
                                         : std::fabs(physicalBlur - shiftBlurKnobAnchor_) > 0.02f))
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
                        if (playbackPickupPending_[channel][control] && HasMoved(control))
                            playbackPickupPending_[channel][control] = false;
                        if (!playbackPickupPending_[channel][control])
                            channels_[channel].controls[control] = current;
                    }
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
        ArmMovementForPage(inputs);
        if (mode_ == Mode::Both)
        {
            mode_ = Mode::Left;
        }
        else if (mode_ == Mode::Left)
            mode_ = Mode::Right;
        else if (granularControlsEnabled_ && mode_ == Mode::Right)
            mode_ = Mode::BothOptions;
        else if (mode_ == Mode::BothOptions)
            mode_ = Mode::LeftOptions;
        else if (mode_ == Mode::LeftOptions)
            mode_ = Mode::RightOptions;
        else
        {
            mode_ = Mode::Both;
            SaveCombinedBase();
            for (std::size_t control = 0; control < ControlCount; ++control)
                lrLatch_[control] = Clamp(inputs[control]);
        }
        if (IsOptionsScreen())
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
            optionShiftHeld_ = false;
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
        return mode_ == Mode::BothOptions || mode_ == Mode::LeftOptions
            || mode_ == Mode::RightOptions;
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
        granularDefaults_ = config;
        for (auto& channel : channels_)
        {
            channel.grainDurationMs = config.grainDurationMs;
            channel.grainDurationVariationPercent = config.grainDurationVariationPercent;
            channel.grainDurationChancePercent = config.grainDurationChancePercent;
            channel.positionSpreadMs = config.positionSpreadMs;
            channel.positionSpreadLoopFraction = 0.0f;
            channel.positionSpreadUsesLoopFraction = false;
            channel.positionSpreadChancePercent = config.positionSpreadChancePercent;
            channel.grainAlignmentMs = config.grainAlignmentMs;
            channel.grainAlignmentEnabled = config.positionSpreadChancePercent <= 50.0f;
            channel.grainOverlap = config.overlap;
            channel.grainOverlapJitterPercent = config.overlapJitterPercent;
            channel.grainInterpolation = config.interpolation;
            channel.pitchSpreadSemitones = config.pitchSpreadSemitones;
            channel.pitchSpreadChancePercent = config.pitchSpreadChancePercent;
            channel.grainVolumeSpreadPercent = config.grainVolumeSpreadPercent;
            channel.grainWindowShape = config.windowShape;
            channel.minFrequencyHz = config.minFrequencyHz;
            channel.maxFrequencyHz = config.maxFrequencyHz;
        }
    }
    void ResetGranularSettings(const float (&inputs)[ControlCount])
    {
        ArmMovementForPage(inputs);
        SetGranularDefaults(granularDefaults_);
        windowUpdateMode_ = WindowUpdateMode::Smooth;
        blurSpeedMode_ = BlurSpeedMode::Continuous;
        for (auto& channel : channels_)
        {
            channel.controls[Warp] = 0.0f;
            channel.controls[Time] = 1.0f;
            channel.controls[Blur] = 0.83f;
            channel.controls[Reflect] = 0.5f;
        }
        for (std::size_t control = 0; control < ControlCount; ++control)
        {
            const float current = Clamp(inputs[control]);
            playbackPickupPrevious_[control] = current;
            shiftLatch_[control] = current;
            for (std::size_t channel = 0; channel < 2; ++channel)
                playbackPickupPending_[channel][control] = true;
        }
        optionWarpPickup_ = optionBlurPickup_ = optionMixPickup_ = true;
        optionTimePickup_ = optionReflectPickup_ = optionAtmospherePickup_ = true;
        optionWarpPrevious_ = Clamp(inputs[Warp]);
        optionBlurPrevious_ = Clamp(inputs[Blur]);
        optionMixPrevious_ = Clamp(inputs[Mix]);
        optionTimePrevious_ = Clamp(inputs[Time]);
        optionReflectPrevious_ = Clamp(inputs[Reflect]);
        optionAtmospherePrevious_ = Clamp(inputs[Atmosphere]);
        optionAtmosphereApplied_ = -1.0f;
        SaveCombinedBase();
    }
    bool IsChannelActive(std::size_t channel) const
    {
        return channel == 0 ? mode_ == Mode::Left || mode_ == Mode::Both
                            : channel == 1
                                  && (mode_ == Mode::Right || mode_ == Mode::Both);
    }

    const Channel& GetChannel(std::size_t index) const { return channels_[index]; }

  private:
    GranularConfig granularDefaults_{};
    static float Clamp(float value)
    {
        return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    }

    static bool MovementActivated(bool& pending, bool moved)
    {
        if (pending && moved)
            pending = false;
        return !pending;
    }

    bool HasMoved(std::size_t control) const
    {
        return std::fabs(movementKnob_[control] - movementAnchorKnob_[control]) > 0.02f
            || std::fabs(movementCv_[control] - movementAnchorCv_[control]) > 0.02f;
    }

    void ArmMovement()
    {
        for (std::size_t control = 0; control < ControlCount; ++control)
        {
            movementAnchorKnob_[control] = movementKnob_[control];
            movementAnchorCv_[control] = movementCv_[control];
        }
    }

    void ArmMovementForPage(const float (&inputs)[ControlCount])
    {
        if (!separateMovementSources_)
            for (std::size_t control = 0; control < ControlCount; ++control)
                movementKnob_[control] = Clamp(inputs[control]);
        ArmMovement();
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
    float movementKnob_[ControlCount]{};
    float movementCv_[ControlCount]{};
    float movementAnchorKnob_[ControlCount]{};
    float movementAnchorCv_[ControlCount]{};
    bool separateMovementSources_ = false;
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
};
}
}
