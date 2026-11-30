#pragma once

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
        Both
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

    enum class PitchMode
    {
        Continuous,
        Semitone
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
        float recordLevel = 0.8f;
        float soundOnSound = 0.0f;
    };

    static float MapTimeRatio(float control)
    {
        control = Clamp(control);
        return control * control;
    }

    static float MapDegradeAmount(float control)
    {
        constexpr float offThreshold = 0.02f;
        control = Clamp(control);
        return control <= offThreshold
             ? 0.0f
             : (control - offThreshold) / (1.0f - offThreshold);
    }

    static float MapPitchRatio(float control)
    {
        // Noon is unison; the endpoints span one octave down/up (two octaves
        // in native vocoder builds).
        control = Clamp(control);
        // The vocoder loses fidelity over time at ratios just off unison, so
        // noon holds exactly 1.0 across a small dead zone.
        constexpr float detent = 0.02f;
        const float offset = control - 0.5f;
        const float magnitude = std::fabs(offset);
        if (magnitude <= detent)
            return 1.0f;
        constexpr float maximumOctaves = 2.0f;
        const float octaves = maximumOctaves * (magnitude - detent) / (0.5f - detent);
        return std::pow(2.0f, offset < 0.0f ? -octaves : octaves);
    }

    static float MapSemitonePitchRatio(float control)
    {
        const float semitones = std::round((Clamp(control) - 0.5f) * 24.0f);
        return std::pow(2.0f, semitones / 12.0f);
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

    static float MapBlurSpeedWithUnityDetent(float control)
    {
        // Exact +1x holds from 80.5% to 85.5% of travel (about 3 o'clock);
        // noon stays 0x and the maximum stays +2x.
        constexpr float detentStart = 0.805f;
        constexpr float detentEnd = 0.855f;
        control = Clamp(control);
        if (control <= 0.5f)
            return MapBlurSpeed(control);
        if (control < detentStart)
            return (control - 0.5f) / (detentStart - 0.5f);
        if (control <= detentEnd)
            return 1.0f;
        return 1.0f + (control - detentEnd) / (1.0f - detentEnd);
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
                float pitchKnobValue = -1.0f,
                bool pitchToggleEnabled = false,
                bool recordingLevelsEnabled = false,
                float mixKnobValue = -1.0f,
                float atmosphereKnobValue = -1.0f)
    {
        shiftActionTriggeredThisUpdate_ = false;
        const float physicalBlur = blurKnobValue < 0.0f
                                ? Clamp(inputs[Blur])
                                : Clamp(blurKnobValue);
        const float physicalPitch = pitchKnobValue < 0.0f
                                 ? Clamp(inputs[Reflect])
                                 : Clamp(pitchKnobValue);
        const float physicalMix = mixKnobValue < 0.0f
                                ? Clamp(inputs[Mix]) : Clamp(mixKnobValue);
        const float physicalAtmosphere = atmosphereKnobValue < 0.0f
                                       ? Clamp(inputs[Atmosphere]) : Clamp(atmosphereKnobValue);
        if (!initialized_)
        {
            Initialize(inputs);
            return;
        }

        if (shiftHeld && !shiftWasHeld_)
        {
            shiftBase_[0] = channels_[0];
            shiftBase_[1] = channels_[1];
            shiftWindowModeToggled_ = false;
            shiftBlurSpeedModeToggled_ = false;
            shiftPitchModeToggled_ = false;
            shiftBlurKnobAnchor_ = physicalBlur;
            shiftPitchKnobAnchor_ = physicalPitch;
            shiftLevelKnobAnchor_[0] = physicalMix;
            shiftLevelKnobAnchor_[1] = physicalAtmosphere;
            shiftedRecordLevel_ = false;
            shiftedSoundOnSound_ = false;
            for (std::size_t control = 0; control < ControlCount; ++control)
                shiftLatch_[control] = Clamp(inputs[control]);
        }
        if (!shiftHeld && shiftWasHeld_ && recordingLevelsEnabled)
        {
            if (shiftedRecordLevel_)
            {
                if (!levelPickup_[0])
                    levelPickupTarget_[0] = shiftLatch_[Mix];
                levelPickup_[0] = true;
                levelPickupPrevious_[0] = Clamp(inputs[Mix]);
            }
            if (shiftedSoundOnSound_)
            {
                if (!levelPickup_[1])
                    levelPickupTarget_[1] = shiftLatch_[Atmosphere];
                levelPickup_[1] = true;
                levelPickupPrevious_[1] = Clamp(inputs[Atmosphere]);
            }
        }
        shiftWasHeld_ = shiftHeld;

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

        if (pitchToggleEnabled && shiftHeld && !shiftPitchModeToggled_
            && std::fabs(physicalPitch - shiftPitchKnobAnchor_) > 0.02f)
        {
            pitchMode_ = pitchMode_ == PitchMode::Continuous
                       ? PitchMode::Semitone
                       : PitchMode::Continuous;
            shiftPitchModeToggled_ = true;
            shiftActionTriggeredThisUpdate_ = true;
        }

        if (recordingLevelsEnabled && shiftHeld)
        {
            UpdateShiftedLevel(inputs, Mix, physicalMix, shiftLevelKnobAnchor_[0],
                               shiftedRecordLevel_, true);
            UpdateShiftedLevel(inputs, Atmosphere, physicalAtmosphere, shiftLevelKnobAnchor_[1],
                               shiftedSoundOnSound_, false);
        }
        if (recordingLevelsEnabled && !shiftHeld)
        {
            UpdateLevelPickup(inputs, Mix, 0);
            UpdateLevelPickup(inputs, Atmosphere, 1);
        }

        if (mode_ == Mode::Both)
        {
            for (std::size_t control = 0; control < ControlCount; ++control)
            {
                if (shiftHeld && IsShiftActionControl(control))
                    continue;
                else if (shiftHeld && IsShiftOnlyControl(control))
                    continue;
                else if (recordingLevelsEnabled && !shiftHeld
                         && ((control == Mix && levelPickup_[0])
                             || (control == Atmosphere && levelPickup_[1])))
                    continue;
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
                else if (shiftHeld && IsShiftOnlyControl(control))
                    continue;
                else if (recordingLevelsEnabled && !shiftHeld
                         && ((control == Mix && levelPickup_[0])
                             || (control == Atmosphere && levelPickup_[1])))
                    continue;
                else
                    channels_[channel].controls[control] = Clamp(inputs[control]);
            }
        }
    }

    void CycleMode(const float (&inputs)[ControlCount])
    {
        if (mode_ == Mode::Both)
            mode_ = Mode::Left;
        else if (mode_ == Mode::Left)
            mode_ = Mode::Right;
        else
        {
            mode_ = Mode::Both;
            SaveCombinedBase();
            for (std::size_t control = 0; control < ControlCount; ++control)
                lrLatch_[control] = Clamp(inputs[control]);
        }
    }

    Mode GetMode() const { return mode_; }
    WindowUpdateMode GetWindowUpdateMode() const { return windowUpdateMode_; }
    BlurSpeedMode GetBlurSpeedMode() const { return blurSpeedMode_; }
    PitchMode GetPitchMode() const { return pitchMode_; }
    bool IsLevelPickupPending(Control control) const
    {
        return control == Mix ? levelPickup_[0]
             : control == Atmosphere && levelPickup_[1];
    }
    bool ShiftActionTriggeredThisUpdate() const
    {
        return shiftActionTriggeredThisUpdate_;
    }
    bool IsChannelActive(std::size_t channel) const
    {
        return channel == 0 ? mode_ != Mode::Right
                            : channel == 1 && mode_ != Mode::Left;
    }

    const Channel& GetChannel(std::size_t index) const { return channels_[index]; }

  private:
    void UpdateShiftedLevel(const float (&inputs)[ControlCount],
                            Control control, float physicalKnob, float knobAnchor,
                            bool& moved, bool recordLevel)
    {
        if (!moved && std::fabs(physicalKnob - knobAnchor) > 0.02f)
            moved = true;
        if (!moved)
            return;
        shiftActionTriggeredThisUpdate_ = true;
        const float value = MapMix(inputs[control]);
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            if (!IsChannelActive(channel))
                continue;
            if (recordLevel)
                channels_[channel].recordLevel = value;
            else
                channels_[channel].soundOnSound = value;
        }
    }

    void UpdateLevelPickup(const float (&inputs)[ControlCount],
                           Control control, std::size_t index)
    {
        if (!levelPickup_[index])
            return;
        const float current = Clamp(inputs[control]);
        const float target = levelPickupTarget_[index];
        const float previous = levelPickupPrevious_[index];
        if (std::fabs(current - target) <= 0.01f
            || (previous < target && current >= target)
            || (previous > target && current <= target))
            levelPickup_[index] = false;
        levelPickupPrevious_[index] = current;
    }

    static float Clamp(float value)
    {
        return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    }

    static bool IsShiftOnlyControl(std::size_t control)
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
    BlurSpeedMode blurSpeedMode_ = BlurSpeedMode::Continuous;
    float shiftBlurKnobAnchor_ = 0.0f;
    bool shiftPitchModeToggled_ = false;
    PitchMode pitchMode_ = PitchMode::Continuous;
    float shiftPitchKnobAnchor_ = 0.0f;
    bool shiftedRecordLevel_ = false;
    bool shiftedSoundOnSound_ = false;
    float shiftLevelKnobAnchor_[2]{};
    bool levelPickup_[2]{};
    float levelPickupPrevious_[2]{};
    float levelPickupTarget_[2]{};
};
}
}
