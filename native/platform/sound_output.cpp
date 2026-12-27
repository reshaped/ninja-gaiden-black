#include "sound_output.h"
#include "bank_buffer.h"
#include "sound_device.h"
#include "stream_buffer.h"
#include "sound/reverb.h"
#include <utility>

namespace
{
uint64_t blanks;
ngb::Listener listener;
ngb::AddedSound added_sound;
ngb::sound::Mix streams, sounds, reverb, added, mix;
ngb::sound::Reverb room;
} // namespace

namespace ngb
{
Listener listen(Listener next)
{
    return std::exchange(listener, std::move(next));
}

void add_sound(AddedSound sound)
{
    added_sound = sound;
}

void pass_sound_blank()
{
    const unsigned frames = sound::blank_frames(blanks++);
    for (auto *part : {&streams, &sounds, &reverb, &added, &mix}) {
        part->clear(frames);
    }
    // A sound's filter and the room hold on to what they were given, so these
    // go on while nobody listens.
    render_bank_buffers(sounds);
    room.set(listener_room());
    room.render(sounds.room_sums(), reverb);
    if (added_sound) {
        added_sound(added);
    }
    if (listener) {
        render_stream_buffers(streams);
        for (const auto *part : {&streams, &sounds, &reverb, &added}) {
            mix.add(*part);
        }
        listener({mix.samples(), streams.sides(), sounds.sides(),
                  reverb.sides(), added.sides()});
    }
    advance_stream_buffers(frames);
    advance_bank_buffers(frames);
}
} // namespace ngb
