#include "mac/display_wake.h"
#import <Foundation/Foundation.h>

namespace ngb::mac
{
struct DisplayWake::State {
    bool visible = false, playing = false;
    id activity;
};

DisplayWake::DisplayWake() : state(std::make_unique<State>())
{
}

DisplayWake::~DisplayWake()
{
    visible(false);
}

void DisplayWake::visible(bool now)
{
    state->visible = now;
    update();
}

void DisplayWake::playing(bool now)
{
    state->playing = now;
    update();
}

void DisplayWake::update()
{
    const bool wanted = state->visible && state->playing;
    if (wanted == (state->activity != nil)) {
        return;
    }
    auto *process = NSProcessInfo.processInfo;
    if (wanted) {
        state->activity =
            [process beginActivityWithOptions:NSActivityIdleDisplaySleepDisabled
                                       reason:@"The game is playing"];
    } else {
        [process endActivity:state->activity];
        state->activity = nil;
    }
}
} // namespace ngb::mac
