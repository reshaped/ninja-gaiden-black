#pragma once
#include "frame/frame.h"
#include <functional>
#include <memory>
#include <span>

namespace ngb
{
class SourceFrame;
}

// Build a picture on every turn, and show each when its turn is over. Both
// belong to the thread that keeps the game.
extern thread_local bool stream_pictures;
extern thread_local std::function<void(
    std::shared_ptr<const ngb::frame::Frame>)>
    show_picture;

// Begin a picture with the draws that come next, and end it before the turn
// does. device_step does both for a stream of them.
void picture_start();
bool picture_started();
std::shared_ptr<const ngb::frame::Frame> picture_finish();
const ngb::SourceFrame &picture_under_way();
// Finish and show the picture, if one was begun.
void picture_end();
// Give up the picture of a turn that never came to its end.
void picture_drop();
// The answer to a visibility test that the game made in this turn, by report
// index. It is the number of samples that the renderer counted for this report
// in the picture five turns ago, and an unobstructed light without that one.
unsigned picture_samples(unsigned report);

// The SDK is about to queue its commands from next on, over those it has
// queued.
void picture_commands(const volatile unsigned *next);
void picture_strip(int group, std::span<const uint16_t> indices);
void picture_movie();
void picture_inline(unsigned type, unsigned count, const void *data,
                    unsigned stride);
// A mesh of the port's own, among the draws of the game. See
// SourceFrame::addition. Without a picture nothing happens, and neither does it
// before the game has drawn anything in this one.
void picture_addition(const ngb::frame::State &state,
                      ngb::frame::Geometry mesh);
