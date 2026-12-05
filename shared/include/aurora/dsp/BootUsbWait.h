#pragma once

#include <cstdint>

namespace aurora
{
namespace dsp
{
class BootUsbWait
{
  public:
    bool ShouldWait(uint32_t elapsedMs, bool present, bool ready)
    {
        sawDevice_ = sawDevice_ || present;
        return !ready && elapsedMs < deviceTimeoutMs
            && (sawDevice_ || elapsedMs < detectionWindowMs);
    }

    static constexpr uint32_t detectionWindowMs = 500;
    static constexpr uint32_t deviceTimeoutMs = 2500;

  private:
    bool sawDevice_ = false;
};
}
}
