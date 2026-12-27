#pragma once
#include <memory>

namespace ngb::mac
{
// Keeps the Mac's display on while somebody can watch the game play. The Mac
// may turn it off as usual at any other time. Use it on the main thread.
class DisplayWake
{
  public:
    DisplayWake();
    ~DisplayWake();
    DisplayWake(const DisplayWake &) = delete;
    DisplayWake &operator=(const DisplayWake &) = delete;
    void visible(bool now);
    void playing(bool now);

  private:
    struct State;
    void update();
    std::unique_ptr<State> state;
};
} // namespace ngb::mac
