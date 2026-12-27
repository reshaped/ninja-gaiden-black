// The app that a person plays with. It mounts the disc, opens the window and
// leaves the rest to the session.
#include "arguments.h"
#include "disc_folder.h"
#include "play.h"
#include "stop.h"
#include "stop_notice.h"
#include "mac/player_profile.h"
#include "mac/window.h"
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#include <algorithm>
#include <cstdio>
#include <exception>
#include <optional>

namespace
{
void alert(NSString *title, const std::string &text)
{
    std::fprintf(stderr, "%s\n", text.c_str());
    auto *alert = [NSAlert new];
    alert.messageText = title;
    alert.informativeText = [NSString stringWithUTF8String:text.c_str()];
    [NSApp activate];
    [alert runModal];
}

void tell(const std::string &text)
{
    alert(@"NGB cannot start.", text);
}

void install_menu()
{
    auto *bar = [NSMenu new];
    auto *app = [NSMenu new];
    [app addItemWithTitle:@"Quit NGB"
                   action:@selector(terminate:)
            keyEquivalent:@"q"];
    auto *item = [NSMenuItem new];
    item.submenu = app;
    [bar addItem:item];
    NSApp.mainMenu = bar;
}

int run(const ngb::app::Arguments &arguments)
{
    if (!MTLCreateSystemDefaultDevice()) {
        tell("This Mac has no Metal device to draw with.");
        return 1;
    }
    std::optional<ngb::content::Disc> disc;
    try {
        disc = ngb::app::open_disc(arguments.folder.value_or(NGB_DISC_ROOT));
    } catch (const ngb::app::DiscComplaint &complaint) {
        std::string text = complaint.what();
        if (!arguments.folder) {
            text += " NGB was built from the disc in that folder and reads it "
                    "while you play. Put the folder back, or start NGB with "
                    "the folder's new path, as native/PLAYING.md shows.";
        }
        tell(text);
        return 1;
    }
    const auto saves = ngb::mac::player_profile();
    // A stop shows the end of this log, and its player may pass that on.
    std::fprintf(
        stderr, "Saves are kept in %s\n",
        [@(saves.c_str()) stringByAbbreviatingWithTildeInPath].UTF8String);
    std::string refused;
    const int result = ngb::mac::run_window(
        NSBundle.mainBundle.resourcePath.fileSystemRepresentation, true,
        arguments.play.quality, [&](ngb::mac::Window &window) {
            std::string unsaved;
            try {
                unsaved =
                    play_session(*disc, saves.c_str(), window, arguments.play);
            } catch (const LaunchError &error) {
                refused = error.what();
                return 1;
            }
            if (!unsaved.empty()) {
                ngb::app::show_unsaved_dialog(unsaved.c_str());
            }
            if (game_left()) {
                ngb::app::show_left_dialog();
            }
            return 0;
        });
    // The session's owner has joined, and AppKit has released the window.
    if (!refused.empty()) {
        tell(refused);
    }
    return result;
}
} // namespace

int main(int argc, char **argv)
{
    const auto arguments =
        ngb::app::read_arguments({argv + 1, argv + (std::max)(argc, 1)});
    if (!arguments) {
        std::fputs("usage: NGB [--flash-step] [--original-look] [--4:3] "
                   "[folder of the extracted disc]\n",
                   stderr);
        return 2;
    }
    @autoreleasepool {
        ngb::report_stops();
        const ngb::app::StopNotice notice(ngb::app::show_stop_dialog);
        ngb::mac::start_appkit();
        install_menu();
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        try {
            return run(*arguments);
        } catch (const ngb::mac::PresentationError &error) {
            alert(@"NGB could not display the game.", error.what());
            return 1;
        } catch (const std::exception &error) {
            tell(error.what());
            return 1;
        }
    }
}
