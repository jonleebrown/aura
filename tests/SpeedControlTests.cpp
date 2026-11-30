#include "aurora/dsp/KarmaControlState.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
using Controls = aurora::dsp::KarmaControlState;

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

bool Near(float left, float right)
{
    return std::fabs(left - right) < 0.00001f;
}

void TestDetent()
{
    Require(Near(Controls::MapBlurSpeedWithUnityDetent(-1.0f), -2.0f)
                && Near(Controls::MapBlurSpeedWithUnityDetent(0.25f), -1.0f)
                && Near(Controls::MapBlurSpeedWithUnityDetent(0.5f), 0.0f)
                && Near(Controls::MapBlurSpeedWithUnityDetent(1.0f), 2.0f),
            "detent preserves endpoints, reverse and zero");
    Require(Controls::MapBlurSpeedWithUnityDetent(0.81f) == 1.0f
                && Controls::MapBlurSpeedWithUnityDetent(0.83f) == 1.0f
                && Controls::MapBlurSpeedWithUnityDetent(0.85f) == 1.0f,
            "detent returns exact unity across its full range");
    Require(Controls::MapBlurSpeedWithUnityDetent(0.80f) < 1.0f
                && Controls::MapBlurSpeedWithUnityDetent(0.86f) > 1.0f,
            "detent exits smoothly on either side");
    float previous = Controls::MapBlurSpeedWithUnityDetent(0.0f);
    for (int i = 1; i <= 10000; ++i)
    {
        const float input = i / 10000.0f;
        const float output = Controls::MapBlurSpeedWithUnityDetent(input);
        Require(output >= previous - 0.000001f && output - previous < 0.001f,
                "continuous speed mapping is monotonic and continuous");
        previous = output;
    }
}

void TestQuantizedMode()
{
    constexpr float steps[] = {-2.0f, -1.5f, -1.25f, -1.0f, -0.5f, -0.25f,
                               0.01f, 0.25f, 0.5f, 1.0f, 1.25f, 1.5f, 2.0f};
    for (std::size_t i = 0; i < 13; ++i)
        Require(Controls::MapQuantizedBlurSpeed(static_cast<float>(i) / 12.0f)
                    == steps[i],
                "quantized mode preserves every exact speed");
    Controls controls;
    float input[Controls::ControlCount]{};
    input[Controls::Blur] = 0.5f;
    controls.Initialize(input);
    controls.Update(input, true, 0.5f);
    controls.Update(input, true, 0.55f);
    Require(controls.GetBlurSpeedMode() == Controls::BlurSpeedMode::Quantized,
            "Shift plus Blur enables quantized mode");
    controls.Update(input, true, 0.6f);
    Require(controls.GetBlurSpeedMode() == Controls::BlurSpeedMode::Quantized,
            "gesture toggles only once per Shift hold");
    controls.Update(input, false, 0.6f);
    controls.Update(input, true, 0.6f);
    controls.Update(input, true, 0.65f);
    Require(controls.GetBlurSpeedMode() == Controls::BlurSpeedMode::Continuous,
            "a second Shift gesture restores continuous mode");
}

void TestSemitonePitch()
{
    for (int semitone = -12; semitone <= 12; ++semitone)
    {
        const float center = 0.5f + semitone / 24.0f;
        const float expected = std::pow(2.0f, semitone / 12.0f);
        Require(Near(Controls::MapSemitonePitchRatio(center), expected),
                "all 25 semitone centers produce the expected ratio");
        if (semitone < 12)
        {
            Require(Near(Controls::MapSemitonePitchRatio(center + 0.49f / 24.0f),
                         expected),
                    "quantization holds below the next midpoint");
            Require(Near(Controls::MapSemitonePitchRatio(center + 0.51f / 24.0f),
                         std::pow(2.0f, (semitone + 1) / 12.0f)),
                    "quantization advances above the midpoint");
        }
    }
    Require(Controls::MapSemitonePitchRatio(-1.0f) == 0.5f
                && Controls::MapSemitonePitchRatio(0.5f) == 1.0f
                && Controls::MapSemitonePitchRatio(2.0f) == 2.0f,
            "pitch endpoints clamp and midpoint is exact unity");

    Controls controls;
    float input[Controls::ControlCount]{};
    input[Controls::Blur] = input[Controls::Reflect] = 0.5f;
    controls.Initialize(input);
    controls.Update(input, true, 0.5f, 0.5f, true);
    input[Controls::Reflect] = 0.8f;
    controls.Update(input, true, 0.5f, 0.5f, true);
    Require(controls.GetPitchMode() == Controls::PitchMode::Continuous,
            "CV changes do not toggle pitch mode");
    controls.Update(input, true, 0.5f, 0.55f, true);
    Require(controls.GetPitchMode() == Controls::PitchMode::Semitone
                && controls.ShiftActionTriggeredThisUpdate(),
            "Shift plus physical pitch movement enables semitone mode");
    Require(Near(controls.GetChannel(0).controls[Controls::Reflect], 0.5f)
                && Near(controls.GetChannel(1).controls[Controls::Reflect], 0.5f),
            "pitch setting is held during Shift");
    controls.Update(input, true, 0.5f, 0.7f, true);
    Require(controls.GetPitchMode() == Controls::PitchMode::Semitone
                && !controls.ShiftActionTriggeredThisUpdate(),
            "pitch toggles only once per Shift hold");
    controls.Update(input, false, 0.5f, 0.7f, true);
    Require(controls.GetPitchMode() == Controls::PitchMode::Semitone,
            "pitch mode remains selected after Shift release");
    controls.Update(input, true, 0.5f, 0.7f, true);
    controls.Update(input, true, 0.5f, 0.75f, true);
    Require(controls.GetPitchMode() == Controls::PitchMode::Continuous
                && controls.GetBlurSpeedMode() == Controls::BlurSpeedMode::Continuous,
            "second pitch gesture restores continuous without changing speed mode");
    controls.Update(input, false, 0.5f, 0.75f, true);
    controls.Update(input, true, 0.5f, 0.75f, false);
    controls.Update(input, true, 0.5f, 0.8f, false);
    Require(controls.GetPitchMode() == Controls::PitchMode::Continuous,
            "pitch toggle remains disabled for other firmware modes");
}
}

int main()
{
    TestDetent();
    TestQuantizedMode();
    TestSemitonePitch();
    return 0;
}
