#pragma once
#include "mac/pads.h"
#include <dispatch/dispatch.h>

@class GCController;

namespace ngb::mac
{
std::shared_ptr<Controller> controller_for(GCController *device,
                                           dispatch_queue_t motors);

// The controllers that the Mac has. Use it on the main thread.
class Controllers
{
  public:
    Controllers();
    // Every motor stops first.
    ~Controllers();
    Controllers(const Controllers &) = delete;
    Controllers &operator=(const Controllers &) = delete;
    // The same object for a controller for as long as it stays.
    const Attached &attached();

  private:
    dispatch_queue_t motors;
    Attached known;
};
} // namespace ngb::mac
