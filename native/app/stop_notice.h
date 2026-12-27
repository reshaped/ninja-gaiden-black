#pragma once
#include <string>
#include <sys/types.h>
#include <thread>

namespace ngb::app
{
// While this lives, a stop of the process also shows its report. What goes to
// stderr is still printed at once. The end of it is kept here, because the
// cause of a stop is printed before anybody knows that it is one.
//
// Make one of these after report_stops, before any other thread starts.
class StopNotice
{
  public:
    // show runs in the process that stops, once the report is complete. It has
    // to leave the notice to another process, as this one ends at once.
    explicit StopNotice(void (*show)(const char *report));
    ~StopNotice();
    StopNotice(const StopNotice &) = delete;
    StopNotice &operator=(const StopNotice &) = delete;

  private:
    std::thread reader_;
};

// The AppleScript of the dialogs. It takes a title and a text.
extern const char *const stop_dialog;

// Run the script without sharing the app's open files. Returns the child's
// PID, or -1 after printing the notice if the interpreter could not start.
pid_t show_dialog(const char *title, const char *text,
                  const char *interpreter = "/usr/bin/osascript");

// Show the report in a dialog that outlives this process.
void show_stop_dialog(const char *report);
// The same for settings that the session could not store, and why.
void show_unsaved_dialog(const char *reason);
// The same for a session that ended because the game left for another program.
void show_left_dialog();
} // namespace ngb::app
