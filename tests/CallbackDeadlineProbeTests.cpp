#include "aurora/dsp/CallbackDeadlineProbe.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

int main()
{
    aurora::dsp::CallbackDeadlineProbe normal(100, 2);
    normal.Start(0xfffffff0U);
    normal.Complete(0x0000003fU);
    normal.Start(0x00000054U);
    normal.Complete(0x000000a5U);
    Require(normal.Finished() && normal.HighAverage(), "average threshold with wrap");
    Require(!normal.OverBudget() && !normal.LongGap(), "normal timing");

    aurora::dsp::CallbackDeadlineProbe late(100, 2);
    late.Start(1000);
    late.Complete(1100);
    late.Start(1150);
    late.Complete(1151);
    Require(late.Finished() && late.OverBudget() && late.LongGap(),
            "exact deadline and gap thresholds latch");
    Require(!late.HighAverage(), "average accounts for all callbacks");

    aurora::dsp::CallbackDeadlineProbe paused(100, 2);
    paused.Start(1);
    paused.Complete(21);
    paused.Pause();
    paused.Start(10000);
    paused.Complete(10020);
    Require(paused.Finished() && !paused.LongGap(), "pause excludes inactive interval");
    Require(paused.TotalCycles() == 40 && paused.TotalBudgetCycles() == 200,
            "measured totals account for both callbacks");
    using aurora::dsp::CallbackLoadBand;
    Require(CallbackLoadBand(0, 0) == 0
                && CallbackLoadBand(0, 100) == 0
                && CallbackLoadBand(24, 100) == 0
                && CallbackLoadBand(25, 100) == 1
                && CallbackLoadBand(49, 100) == 1
                && CallbackLoadBand(50, 100) == 2
                && CallbackLoadBand(74, 100) == 2
                && CallbackLoadBand(75, 100) == 3
                && CallbackLoadBand(99, 100) == 3
                && CallbackLoadBand(100, 100) == 4
                && CallbackLoadBand(150, 100) == 4,
            "stage percentage bands use exact inclusive thresholds");
    Require(CallbackLoadBand(1, 5) == 0 && CallbackLoadBand(2, 5) == 1
                && CallbackLoadBand(3, 5) == 2 && CallbackLoadBand(4, 5) == 3
                && CallbackLoadBand(UINT64_MAX - 1, UINT64_MAX) == 3,
            "bands round fractional thresholds up without overflow");
    return 0;
}
