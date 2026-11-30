#include "aurora/dsp/KarmaControlState.h"
#include "aurora/dsp/RecordGesture.h"
#include "aurora/dsp/StereoLooper.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
using Controls = aurora::dsp::KarmaControlState;
using Looper = aurora::dsp::StereoLooper;

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

bool Near(float a, float b) { return std::fabs(a - b) < 0.00001f; }

void TestControls()
{
    Controls controls;
    float values[Controls::ControlCount]{};
    values[Controls::Mix] = 0.4f;
    values[Controls::Atmosphere] = 0.6f;
    controls.Initialize(values);
    controls.Update(values, true, 0, 0, true, true);
    controls.Update(values, true, 0, 0, true, true);
    Require(Near(controls.GetChannel(0).recordLevel, 0.8f)
                && Near(controls.GetChannel(0).soundOnSound, 0.0f),
            "pressing Shift alone preserves stored record settings");
    values[Controls::Mix] = 0.2f;
    values[Controls::Atmosphere] = 1.0f;
    controls.Update(values, true, 0, 0, true, true);
    Require(Near(controls.GetChannel(0).recordLevel, Controls::MapMix(0.2f))
                && Near(controls.GetChannel(1).soundOnSound, 1.0f)
                && controls.ShiftActionTriggeredThisUpdate(),
            "shifted knobs set stereo record and retention levels");
    Require(Near(controls.GetChannel(0).controls[Controls::Mix], 0.4f)
                && Near(controls.GetChannel(0).controls[Controls::Atmosphere], 0.6f),
            "shifted movement leaves monitor settings unchanged");
    controls.Update(values, false, 0, 0, true, true);
    Require(Near(controls.GetChannel(0).controls[Controls::Mix], 0.4f)
                && Near(controls.GetChannel(0).controls[Controls::Atmosphere], 0.6f),
            "Shift release does not jump monitor levels");
    values[Controls::Mix] = 0.4f;
    values[Controls::Atmosphere] = 0.6f;
    controls.Update(values, false, 0, 0, true, true);
    values[Controls::Mix] = 0.7f;
    values[Controls::Atmosphere] = 0.8f;
    controls.Update(values, false, 0, 0, true, true);
    Require(Near(controls.GetChannel(0).controls[Controls::Mix], 0.7f)
                && Near(controls.GetChannel(0).controls[Controls::Atmosphere], 0.8f),
            "monitor knobs resume after pickup");
    controls.CycleMode(values);
    controls.Update(values, true, 0, 0, true, true);
    values[Controls::Mix] = 0.0f;
    controls.Update(values, true, 0, 0, true, true);
    Require(Near(controls.GetChannel(0).recordLevel, 0.0f)
                && Near(controls.GetChannel(1).recordLevel, Controls::MapMix(0.2f)),
            "left mode changes only left record level");

    Controls physical;
    float cvValues[Controls::ControlCount]{};
    cvValues[Controls::Mix] = 0.5f;
    physical.Initialize(cvValues);
    physical.Update(cvValues, true, 0, 0, true, true, 0.5f, 0.0f);
    cvValues[Controls::Mix] = 0.8f;
    physical.Update(cvValues, true, 0, 0, true, true, 0.5f, 0.0f);
    Require(!physical.ShiftActionTriggeredThisUpdate()
                && Near(physical.GetChannel(0).recordLevel, 0.8f),
            "CV movement alone does not activate a shifted adjustment");
    physical.Update(cvValues, true, 0, 0, true, true, 0.8f, 0.0f);
    physical.Update(cvValues, false, 0, 0, true, true, 0.8f, 0.0f);
    physical.Update(cvValues, true, 0, 0, true, true, 0.8f, 0.0f);
    cvValues[Controls::Mix] = 0.9f;
    physical.Update(cvValues, true, 0, 0, true, true, 0.9f, 0.0f);
    physical.Update(cvValues, false, 0, 0, true, true, 0.9f, 0.0f);
    cvValues[Controls::Mix] = 0.7f;
    physical.Update(cvValues, false, 0, 0, true, true, 0.7f, 0.0f);
    Require(physical.IsLevelPickupPending(Controls::Mix)
                && Near(physical.GetChannel(0).controls[Controls::Mix], 0.5f),
            "repeated Shift holds retain the original monitor pickup target");
    cvValues[Controls::Mix] = 0.5f;
    physical.Update(cvValues, false, 0, 0, true, true, 0.5f, 0.0f);
    Require(!physical.IsLevelPickupPending(Controls::Mix),
            "original monitor value releases pickup");
}

void TestGesture()
{
    aurora::dsp::RecordGesture gesture;
    Require(!gesture.Update(false, false), "idle does not start replacement");
    Require(!gesture.Update(true, false) && !gesture.Update(true, true),
            "Shift during overdub does not start replacement");
    Require(!gesture.Update(false, true) && gesture.Update(true, true),
            "Shift before Record starts replacement");
    Require(!gesture.Update(true, false) && !gesture.Update(true, true),
            "releasing Shift ends replacement without restarting during held Record");
    Require(!gesture.Update(false, false), "release resets record gesture");
}

void TestRecording()
{
    constexpr std::size_t n = 64;
    std::array<float, n> left{}, right{}, inL{}, inR{}, outL{}, outR{};
    Looper looper;
    Require(looper.Initialize(left.data(), right.data(), n, n), "looper initializes");
    inL.fill(0.4f);
    inR.fill(-0.2f);
    Looper::ChannelParameters l, r;
    l.inputLevel = r.inputLevel = 0.0f;
    l.loopLevel = r.loopLevel = 0.0f;
    l.recordLevel = r.recordLevel = 0.5f;
    l.soundOnSound = r.soundOnSound = 1.0f;
    l.record = r.record = true;
    l.recordFromStart = r.recordFromStart = true;
    left.fill(0.8f);
    right.fill(0.7f);
    looper.ProcessBlock(inL.data(), inR.data(), outL.data(), outR.data(), n, l, r);
    Require(Near(left[0], 0.2f) && Near(right[0], -0.1f),
            "new recording applies record level but ignores old samples");
    l.record = r.record = false;
    l.recordFromStart = r.recordFromStart = false;
    looper.ProcessBlock(inL.data(), inR.data(), outL.data(), outR.data(), 1, l, r);
    l.record = r.record = true;
    l.soundOnSound = 1.0f;
    r.soundOnSound = 0.5f;
    looper.ProcessBlock(inL.data(), inR.data(), outL.data(), outR.data(), n, l, r);
    Require(Near(left[0], 0.4f) && Near(right[0], -0.15f),
            "overdub adds input independently to retained stored stereo samples");
    l.record = r.record = false;
    looper.ProcessBlock(inL.data(), inR.data(), outL.data(), outR.data(), 1, l, r);
    l.record = true;
    l.soundOnSound = 0.0f;
    r.record = false;
    looper.ProcessBlock(inL.data(), inR.data(), outL.data(), outR.data(), n, l, r);
    Require(Near(left[0], 0.2f) && Near(right[0], -0.15f),
            "zero retention replaces only the selected channel");
    l.record = false;
    looper.ProcessBlock(inL.data(), inR.data(), outL.data(), outR.data(), 1, l, r);
    l.record = true;
    l.recordLevel = 1.0f;
    l.soundOnSound = 1.0f;
    left.fill(0.8f);
    looper.ProcessBlock(inL.data(), inR.data(), outL.data(), outR.data(), n, l, r);
    Require(Near(left[0], 1.2f), "overdub sum is not silently clipped");
    l.record = false;
    looper.ProcessBlock(inL.data(), inR.data(), outL.data(), outR.data(), 1, l, r);
    l.record = true;
    l.recordFromStart = true;
    looper.ProcessBlock(inL.data(), inR.data(), outL.data(), outR.data(), n, l, r);
    Require(Near(left[0], 0.4f), "replacement ignores previous loop retention");
}
}

int main()
{
    TestControls();
    TestGesture();
    TestRecording();
    return 0;
}
