#include "appkit_quit.h"
#import <AppKit/AppKit.h>
#include <cassert>

// AppKit has to get this from its run loop, as it gets the real ones. Inside a
// block of the main queue it would wait for that same queue, and an event for
// this process is handled on the thread that sends it.
void quit_by_appkit()
{
    CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{
      [NSApp terminate:nil];
    });
    CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{
      auto *quit = [NSAppleEventDescriptor
          appleEventWithEventClass:kCoreEventClass
                           eventID:kAEQuitApplication
                  targetDescriptor:[NSAppleEventDescriptor
                                       currentProcessDescriptor]
                          returnID:kAutoGenerateReturnID
                     transactionID:kAnyTransactionID];
      NSError *error = nil;
      [quit sendEventWithOptions:NSAppleEventSendNoReply
                         timeout:1
                           error:&error];
      assert(!error);
    });
    CFRunLoopWakeUp(CFRunLoopGetMain());
}
