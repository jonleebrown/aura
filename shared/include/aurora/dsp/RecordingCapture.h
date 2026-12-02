#pragma once

#include <cstddef>

namespace aurora
{
namespace dsp
{
class RecordingCapture
{
  public:
    struct Result
    {
        bool fromStart;
        bool finishCapturedWindow;
    };

    Result Update(bool recordHeld,
                  bool shiftHeld,
                  bool blocked,
                  std::size_t frames,
                  std::size_t capacity,
                  std::size_t& workingLoopSamples)
    {
        if (blocked)
        {
            Reset();
            return {false, false};
        }

        const bool shiftRecord = shiftHeld && recordHeld;
        const bool emptyRecord = workingLoopSamples == 0 && recordHeld;
        const bool wasEmptyRecord = emptyRecordActive_;
        if (emptyRecord != emptyRecordActive_)
        {
            if (emptyRecord)
                emptySamples_ = 0;
            else
            {
                workingLoopSamples = emptySamples_ > 0 ? emptySamples_ : 1;
                pending_ = true;
            }
            emptyRecordActive_ = emptyRecord;
        }
        if (emptyRecord)
            AddFrames(emptySamples_, frames, capacity);

        if (shiftRecord != shiftRecordActive_)
        {
            if (shiftRecord)
                shiftSamples_ = 0;
            else if (shiftRecordActive_ && !wasEmptyRecord)
            {
                workingLoopSamples = shiftSamples_ > 0 ? shiftSamples_ : 1;
                pending_ = true;
            }
            shiftRecordActive_ = shiftRecord;
        }
        if (shiftRecord)
            AddFrames(shiftSamples_, frames, capacity);

        return {shiftRecord || emptyRecord, pending_ && !recordHeld};
    }

    void Finish() { pending_ = false; }

    void Reset()
    {
        shiftRecordActive_ = false;
        emptyRecordActive_ = false;
        shiftSamples_ = 0;
        emptySamples_ = 0;
        pending_ = false;
    }

  private:
    static void AddFrames(std::size_t& samples,
                          std::size_t frames,
                          std::size_t capacity)
    {
        const std::size_t remaining = capacity - samples;
        samples += frames < remaining ? frames : remaining;
    }

    bool shiftRecordActive_ = false;
    bool emptyRecordActive_ = false;
    bool pending_ = false;
    std::size_t shiftSamples_ = 0;
    std::size_t emptySamples_ = 0;
};
}
}
