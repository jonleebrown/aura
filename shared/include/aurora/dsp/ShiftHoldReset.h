#pragma once

#include <cstdint>

namespace aurora
{
namespace dsp
{
class ShiftHoldReset
{
  public:
    bool Update(bool held, bool activity, uint32_t now)
    {
        if (!held)
        {
            held_ = false;
            return false;
        }
        if (!held_)
        {
            held_ = true;
            cancelled_ = false;
            triggered_ = false;
            elapsedSeconds_ = 0;
            pulse_ = false;
            started_ = now;
        }
        cancelled_ = cancelled_ || activity;
        if (!cancelled_ && !triggered_)
        {
            const uint32_t seconds = (now - started_) / 1000;
            if (seconds > elapsedSeconds_ && seconds < 3)
            {
                elapsedSeconds_ = seconds;
                pulse_ = true;
            }
        }
        if (!cancelled_ && !triggered_ && now - started_ >= holdMs)
        {
            triggered_ = true;
            return true;
        }
        return false;
    }

    bool TakePulse()
    {
        const bool pulse = pulse_;
        pulse_ = false;
        return pulse;
    }

    static constexpr uint32_t holdMs = 3000;

  private:
    uint32_t started_ = 0;
    bool held_ = false;
    bool cancelled_ = false;
    bool triggered_ = false;
    uint32_t elapsedSeconds_ = 0;
    bool pulse_ = false;
};
}
}
