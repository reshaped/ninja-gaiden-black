#include "file/partition.h"
#include "movie/movie.h"
#include "sound/stream.h"

void track_retry_step(void)
{
    if (!track_retry_waiting) {
        return;
    }
    for (int i = 0; i < SOUND_STREAMS; i++) {
        SoundStream *track = &streams[i];
        if (track->player && (track->kind == STREAM_KIND_TRACK ||
                              track->kind == STREAM_KIND_TRACK_FADING_IN)) {
            track_retry_waiting = 0;
            track_retry_frames = 0;
            return;
        }
    }
    if (track_fade_frames) {
        track_retry_volume = (float)track_fade_target;
        track_fade_frames = 0;
    }
    if (track_retry_frames > 0) {
        if (!archive_file_busy(archive_read_current)) {
            track_retry_frames--;
        }
        return;
    }
    if (tracks_paused_for_movie) {
        return;
    }
    int stream = stream_find_free();
    track_retry_stream = stream;
    if (stream != -1) {
        track_retry_waiting = 0;
        track_retry_frames = 0;
        const int &volume = (int)track_retry_volume;
        track_start(track_retry_sound, stream, volume);
    }
}
