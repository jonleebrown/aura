#pragma once

#include <atomic>
#include <cstdint>

namespace aurora::dsp
{
class CallbackDeadlineProbe
{
  public:
    CallbackDeadlineProbe(uint32_t budgetCycles, uint32_t targetBlocks)
        : budgetCycles_(budgetCycles), targetBlocks_(targetBlocks) {}

    void Start(uint32_t now)
    {
        start_ = now;
        if (previousMeasured_ && now - previousStart_ >= budgetCycles_ + budgetCycles_ / 2)
            longGap_ = true;
        previousStart_ = now;
        previousMeasured_ = true;
    }

    void Pause() { previousMeasured_ = false; }

    void Complete(uint32_t now)
    {
        const uint32_t duration = now - start_;
        if (duration >= budgetCycles_)
            overBudget_ = true;
        totalCycles_ += duration;
        if (++count_ == targetBlocks_)
        {
            highAverage_ = totalCycles_ * 5 >=
                           static_cast<uint64_t>(budgetCycles_) * count_ * 4;
            finished_.store(true, std::memory_order_release);
        }
    }

    bool Finished() const { return finished_.load(std::memory_order_acquire); }
    bool Started() const { return count_ != 0; }
    uint64_t TotalCycles() const { return totalCycles_; }
    uint64_t TotalBudgetCycles() const
    {
        return static_cast<uint64_t>(budgetCycles_) * count_;
    }
    bool OverBudget() const { return overBudget_; }
    bool LongGap() const { return longGap_; }
    bool HighAverage() const { return highAverage_; }

  private:
    const uint32_t budgetCycles_;
    const uint32_t targetBlocks_;
    uint32_t start_ = 0;
    uint32_t previousStart_ = 0;
    uint32_t count_ = 0;
    uint64_t totalCycles_ = 0;
    bool overBudget_ = false;
    bool longGap_ = false;
    bool highAverage_ = false;
    bool previousMeasured_ = false;
    std::atomic<bool> finished_{false};
};

inline unsigned CallbackLoadBand(uint64_t cycles, uint64_t budgetCycles)
{
    if (budgetCycles == 0)
        return 0;
    if (cycles >= budgetCycles)
        return 4;
    const uint64_t quarter = budgetCycles / 4;
    const uint64_t remainder = budgetCycles % 4;
    if (cycles >= quarter * 3 + (remainder * 3 + 3) / 4)
        return 3;
    if (cycles >= quarter * 2 + (remainder + 1) / 2)
        return 2;
    if (cycles >= quarter + (remainder != 0))
        return 1;
    return 0;
}
}
