#include "aurora/dsp/ProgressWatchdog.h"

#include <cstdio>
#include <cstdlib>

namespace
{
void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
}

int main()
{
    using aurora::dsp::ProgressWatchdog;
    ProgressWatchdog watchdog(100);
    watchdog.MainProgress(0);
    watchdog.MainProgress(1000);
    Require(!watchdog.CallbackStalled(), "no callback alarm before first completion");
    watchdog.CallbackStarted(1099);
    Require(!watchdog.MainStalled(), "main progress below threshold");
    watchdog.CallbackStarted(1100);
    Require(watchdog.MainStalled(), "main stall at threshold");
    watchdog.CallbackCompleted(1100);
    watchdog.MainProgress(1199);
    Require(!watchdog.CallbackStalled(), "callback progress below threshold");
    watchdog.MainProgress(1200);
    Require(watchdog.CallbackStalled(), "callback stall at threshold");
    watchdog.CallbackCompleted(1201);
    watchdog.MainProgress(1201);
    Require(watchdog.CallbackStalled() && watchdog.MainStalled(),
            "alarms remain latched after recovery");

    ProgressWatchdog wrapped(100);
    wrapped.MainProgress(UINT32_MAX - 49U);
    wrapped.CallbackStarted(49U);
    Require(!wrapped.MainStalled(), "counter wrap below threshold");
    wrapped.CallbackStarted(50U);
    Require(wrapped.MainStalled(), "counter wrap at threshold");
    wrapped.CallbackCompleted(UINT32_MAX - 49U);
    wrapped.MainProgress(50U);
    Require(wrapped.CallbackStalled(), "callback counter wrap at threshold");
    return 0;
}
