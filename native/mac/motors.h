#pragma once
#include <cstdint>
#include <memory>

@class GCDeviceHaptics;

namespace ngb::mac
{
// The motors of one controller. Without haptics it has none. An engine takes a
// while to start, so all of it happens on a queue and nobody waits for it.
class Motors
{
  public:
    Motors(GCDeviceHaptics *haptics, dispatch_queue_t queue);
    // The motors stop.
    ~Motors();
    Motors(const Motors &) = delete;
    Motors &operator=(const Motors &) = delete;
    // The speeds of the slow motor and the fast one, up to 65535.
    void drive(uint16_t left, uint16_t right);

  private:
    struct State;
    std::shared_ptr<State> state;
};
} // namespace ngb::mac
