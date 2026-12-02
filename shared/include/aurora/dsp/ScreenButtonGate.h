#pragma once

namespace aurora
{
namespace dsp
{
class ScreenButtonGate
{
  public:
    struct State
    {
        bool record;
        bool erase;
    };

    State Update(bool optionsScreen, bool record, bool erase)
    {
        if (optionsScreen)
        {
            recordBlocked_ = true;
            eraseBlocked_ = true;
            return {false, false};
        }
        if (!record)
            recordBlocked_ = false;
        if (!erase)
            eraseBlocked_ = false;
        return {record && !recordBlocked_, erase && !eraseBlocked_};
    }

  private:
    bool recordBlocked_ = false;
    bool eraseBlocked_ = false;
};
}
}
