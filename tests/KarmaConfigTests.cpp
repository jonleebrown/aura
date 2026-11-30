#include "aurora/dsp/KarmaConfig.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
using aurora::dsp::KarmaConfig;
using aurora::dsp::KarmaTuning;

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

bool Parse(const char* text, KarmaConfig& config)
{
    return config.Parse(text, std::strlen(text));
}
}

int main()
{
    KarmaConfig config;
    Require(Parse("{\n\t\"settings\": {\n\t\t\"transient-reset-percent\": 40,\n"
                  "\t\t\"loop-fade-ms\": 12.5\n\t}\n}", config)
                && config.Get(KarmaConfig::TransientResetPercent) == 40.0
                && std::fabs(config.Get(KarmaConfig::LoopFadeMs) - 12.5) < 1.0e-9
                && !config.Has(KarmaConfig::FftSize),
            "reads integers and decimals");

    Require(Parse("{\"transient-reset-percent\" :  999, \"loop-fade-ms\": -4,"
                  "\"window-hold-percent\":0}", config)
                && config.Get(KarmaConfig::TransientResetPercent) == 100.0
                && config.Get(KarmaConfig::LoopFadeMs) == 0.1
                && config.Get(KarmaConfig::WindowHoldPercent) == 0.0,
            "clamps values");

    KarmaConfig missing;
    Require(!Parse("{\"settings\":{\"other\":1}}", missing),
            "ignores unknown keys");
    Require(!Parse("{\"transient-reset-percent\": \"high\"}", missing)
                && !Parse("{\"transient-reset-percent\"", missing)
                && !Parse("", missing),
            "ignores malformed values");
    Require(!config.Parse(nullptr, 0), "ignores null text");

    KarmaConfig all;
    Require(Parse("{\"fft-size\":2048,\"hop-size\":256,\"peak-phase-locking\":0,"
                  "\"transient-reset-percent\":25,\"transient-trigger-max-percent\":20,"
                  "\"transient-trigger-curve\":1.5,\"transient-floor-percent\":0.5,"
                  "\"transient-floor-memory-ms\":200,\"window-hold-percent\":0.2,"
                  "\"loop-fade-ms\":40,\"start-length-smooth-ms\":10,"
                  "\"jump-fade-ms\":8,\"window-shape\":2,\"interpolation\":1,"
                  "\"quiet-bin-floor-db\":-45}", all),
            "parses every setting");
    Require(all.Apply(), "valid FFT pair applies");
    Require(KarmaTuning::fftSize == 2048 && KarmaTuning::hopSize == 256
                && KarmaTuning::peakLocking == 0
                && KarmaTuning::windowShape == 2 && KarmaTuning::interpolation == 1
                && std::fabs(KarmaTuning::quietBinFloorDb + 45.0f) < 1e-4f
                && KarmaTuning::transientPercent == 25
                && std::fabs(KarmaTuning::transientTriggerMaxPercent - 20.0f) < 1e-5f
                && std::fabs(KarmaTuning::transientTriggerCurve - 1.5f) < 1e-5f
                && std::fabs(KarmaTuning::transientFloorPercent - 0.5f) < 1e-5f
                && std::fabs(KarmaTuning::transientMemoryMs - 200.0f) < 1e-3f
                && std::fabs(KarmaTuning::windowHoldPercent - 0.2f) < 1e-5f
                && std::fabs(KarmaTuning::LoopFadeSamples() - 1920.0f) < 1e-2f
                && std::fabs(KarmaTuning::StartLengthSmoothSamples() - 480.0f) < 1e-2f
                && std::fabs(KarmaTuning::JumpFadeSamples() - 384.0f) < 1e-2f,
            "applies every setting");

    KarmaConfig bad;
    Require(Parse("{\"fft-size\":1000,\"hop-size\":100}", bad) && !bad.Apply()
                && KarmaTuning::fftSize == 2048,
            "an invalid FFT pair is rejected and leaves the sizes alone");
    Require(Parse("{\"fft-size\":512,\"hop-size\":512}", bad) && !bad.Apply(),
            "overlap below 4x is rejected");
    return 0;
}
