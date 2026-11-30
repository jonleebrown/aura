#pragma once

namespace aurora::dsp
{
class RecordGesture
{
  public:
    bool Update(bool recordHeld, bool shiftHeld)
    {
        if (recordHeld && !recordWasHeld_)
            replacement_ = shiftHeld;
        if (!recordHeld || !shiftHeld)
            replacement_ = false;
        recordWasHeld_ = recordHeld;
        return replacement_ && shiftHeld && recordHeld;
    }

  private:
    bool recordWasHeld_ = false;
    bool replacement_ = false;
};
}
