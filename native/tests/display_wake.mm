// Whether the Mac holds its display on for this process, as the Mac itself has
// it. Nothing here opens a window.
#include "mac/display_wake.h"
#import <Foundation/Foundation.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <optional>
#include <thread>
#include <unistd.h>

using namespace std::chrono_literals;

static unsigned held()
{
    CFDictionaryRef all = nullptr;
    assert(IOPMCopyAssertionsByProcess(&all) == kIOReturnSuccess);
    NSDictionary *processes = CFBridgingRelease(all);
    unsigned count = 0;
    for (NSDictionary *one in processes[@(getpid())]) {
        count += [one[(__bridge NSString *)kIOPMAssertionTypeKey]
            isEqual:(__bridge NSString *)
                        kIOPMAssertionTypePreventUserIdleDisplaySleep];
    }
    return count;
}

// The Mac may take a moment to hear of a change.
static void expect(unsigned count)
{
    for (int i = 0; held() != count; ++i) {
        assert(i < 200);
        std::this_thread::sleep_for(10ms);
    }
    std::this_thread::sleep_for(20ms);
    assert(held() == count);
}

int main()
{
    @autoreleasepool {
        std::optional<ngb::mac::DisplayWake> wake(std::in_place);
        expect(0);
        wake->playing(true);
        expect(0);
        wake->visible(true);
        expect(1);
        wake->visible(true);
        wake->playing(true);
        expect(1);
        wake->playing(false);
        expect(0);
        wake->playing(true);
        expect(1);
        wake->visible(false);
        expect(0);
        wake->visible(true);
        expect(1);
        wake.reset();
        expect(0);
        std::puts("The display stays on only for a game that plays in view");
    }
}
