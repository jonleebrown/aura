#pragma once

#include <cstdint>

namespace aurora::dsp
{
class ProgressWatchdog
{
  public:
    explicit ProgressWatchdog(uint32_t thresholdCycles)
        : thresholdCycles_(thresholdCycles) {}

    void MainProgress(uint32_t now)
    {
        if (callbackSeen_ && now - lastCallback_ >= thresholdCycles_)
            callbackStalled_ = true;
        lastMain_ = now;
        mainSeen_ = true;
    }

    void CallbackStarted(uint32_t now)
    {
        if (mainSeen_ && now - lastMain_ >= thresholdCycles_)
            mainStalled_ = true;
    }

    void CallbackCompleted(uint32_t now)
    {
        lastCallback_ = now;
        callbackSeen_ = true;
    }

    bool CallbackStalled() const { return callbackStalled_; }
    bool MainStalled() const { return mainStalled_; }

  private:
    const uint32_t thresholdCycles_;
    volatile uint32_t lastMain_ = 0;
    volatile uint32_t lastCallback_ = 0;
    volatile bool mainSeen_ = false;
    volatile bool callbackSeen_ = false;
    volatile bool callbackStalled_ = false;
    volatile bool mainStalled_ = false;
};
}
