// each new handle inherits 100 settings from the library. pass a null handle to
// SFD_SetCond to update the defaults
#ifndef SOFDEC_SFD_CONDITION_H
#define SOFDEC_SFD_CONDITION_H

#ifdef __cplusplus
extern "C" {
#endif

struct SfdHandle;

#define SFD_CONDITIONS 100

// SFD_Create copies these library settings to MPV_COND_RECOVER and
// MPV_COND_DECODE. changing them on a handle has no effect. SFD_SetMpvCond
// updates the decoder directly
#define SFD_COND_MPV_RECOVER 0
#define SFD_COND_MPV_DECODE 1
// 0 to skip the I, the P or the B pictures
#define SFD_COND_DECODE_I 2
#define SFD_COND_DECODE_P 3
#define SFD_COND_DECODE_B 4
// 1 enables the corresponding track. SFD clears the setting for a missing track
// or a stream still empty after preparation. if the library setting was 0 at
// creation, leave it at 0. if the track exists in that case, SFD_Destroy
// dereferences null, as does SFD_Stop after playback starts
#define SFD_COND_VIDEO 5
#define SFD_COND_AUDIO 6
// 0 to skip a B or P picture that MPV finds a plain copy of its references
#define SFD_COND_DECODE_EMPTY 7
// leave it 0. otherwise SFD_Stop counts an uninitialized number of bytes as
// supplied, and ends the supply
#define SFD_COND_REFEED 8
// 1 to find every picture due at once
#define SFD_COND_DISPLAY_ALWAYS 14
// clock source, one of SFD_CLOCK_. SFD_Create selects SFD_CLOCK_AUDIO for a
// handle with audio, leaving the saved default unchanged. SFD_Stop restores
// that default
//
// during preparation, switch from audio to vsync if audio is absent and from
// vsync to audio if video is absent
#define SFD_COND_CLOCK 15
// the clock's time past which play finishes, in units of 1 / SFD_COND_END_UNIT
// second, or SFD_NO_END_TIME
#define SFD_COND_END_TIME 20
#define SFD_COND_END_UNIT 21
#define SFD_NO_END_TIME (-4)
// the bytes to be supplied before play may start, or the system stream's size
// where that is less
#define SFD_COND_PREP_BYTES 22
// pictures to decode before playback, capped at SfdCreateParam.nfrm_pool_wk.
// SFD_ALL_FRAMES requests the full pool
#define SFD_COND_PREP_FRAMES 23
#define SFD_ALL_FRAMES (-1)
// select which tracks must finish to end playback. if only one track plays,
// preparation selects it. SFD_END_BOTH falls back to SFD_END_EITHER unless
// SFD_COND_AUDIO_CLOCK is enabled and a performance counter is available
#define SFD_COND_END_TRIGGER 25
#define SFD_END_BOTH 0
#define SFD_END_AUDIO 1
#define SFD_END_VIDEO 2
#define SFD_END_EITHER 3
// 1 to report the ADXT player's errors to the handle, each ending its audio
#define SFD_COND_AUDIO_ERRORS 26
#define SFD_COND_AUDIO_SERVER_FREQUENCY 27 // as ADXT_SetSvrFreq takes it
// it has no effect: SFD_SetMpvCond makes its MPV_COND_LUMA_OFFSET 0
#define SFD_COND_Y16 28
// the number of the video and the audio stream to play, or SFD_ANY_CHANNEL for
// the first seen. SFD_COND_SWITCH_AT_WRAP says when a change takes effect
#define SFD_COND_VIDEO_CHANNEL 29
#define SFD_COND_AUDIO_CHANNEL 30
#define SFD_ANY_CHANNEL (-1)
// callback for each decoded or skipped picture, or 0 to disable
// void (*)(SfdHandle *sfd, int coding_type, SfdCounts *counts)
#define SFD_COND_DECODE_CALLBACK 36
#define SFD_COND_SKIP_CALLBACK 37
// the most late pictures to skip in a row, at normal speed or slower
#define SFD_COND_LATE_SKIPS 38
// 1 to skip no picture. SFD_PLAY_HEADERS overrules it
#define SFD_COND_DECODE_ALL 39
// how long a picture takes to decode, in units of 1 / SFD_COND_DECODE_UNIT
// second. a picture due sooner than that is skipped as late
#define SFD_COND_DECODE_TIME 42
#define SFD_COND_DECODE_UNIT 43
// how early a picture is due, in thousandths of a vertical blank
#define SFD_COND_DISPLAY_DELAY 44
// only used with SFD_COND_DISPLAY_ALWAYS. before the first displayed frame,
// video playback waits for vsync_due_time to reach this delay or for the tracks
// to end. vsync_due_time starts at -1, so a nonnegative delay can block
// playback until the tracks end
#define SFD_COND_DRAW_DELAY 45
// how far off the clock's time a picture still counts as on time, in
// ten-thousandths of a second. SFD_CLOCK_VSYNC doesn't use it
#define SFD_COND_DRAW_MARGIN 46
// SFD_PLAY_HEADERS to skip every picture, and to have SFD_Start only make the
// handle stand by
#define SFD_COND_PLAY_MODE 47
#define SFD_PLAY_HEADERS 1
// where a seek reads on from: the next group at 1, or the next sequence header
// at 0. nothing in this build seeks
#define SFD_COND_SEEK_GROUP 48
// 1 to join the movies supplied end to end
#define SFD_COND_CONCAT 49
// the whole seconds the clock may stand still while audio plays, or 0 for no
// limit. past them the handle reports an error and finishes, but its audio
// output isn't stopped
#define SFD_COND_TIMEOUT 51
// 1 derives each group's timecode from its first picture's timestamp. if the
// timestamp is absent, continue from the previous picture. 0 changes to 1 at
// the first picture. other values preserve the group timecodes
#define SFD_COND_RECKON_TIMECODES 52
// the seconds between two timecodes that break the run of them. nothing in this
// build reaches the test that reads it
#define SFD_COND_TIMECODE_GAP 53
// the movie's time at which play finishes, in milliseconds
#define SFD_COND_PLAY_LIMIT 54
// when to change video or audio channels. at 1, switch when the stream number
// drops below the previous packet's. at 0, switch on a packet from the first
// stream seen. video packets must also begin with a sequence or group header
#define SFD_COND_SWITCH_AT_WRAP 55
// 1 to read on past the system stream's end code, or the video's
#define SFD_COND_SKIP_SYSTEM_END 56
#define SFD_COND_SKIP_SEQUENCE_END 57
// mode 2 selects video stream 2 if system headers list at least two video
// streams. a movie with only streams 0 and 1 then shows no video. other modes
// start with the first stream seen
#define SFD_COND_FIRST_VIDEO 59
// 1 to have play wait until the video stream has filled for its first picture's
// VBV delay, or is full
#define SFD_COND_VBV_PREFILL 60
// as the audio track is made, it takes the library's conditions from here to
// SFD_COND_NEXT_OFFSET. set on a handle, they do nothing
#define SFD_COND_TIMER_CHANNEL 61 // as sfd_tmr_init takes it
// the drifts the audio clock averages, at most SFD_MOVAVE_HISTORY
#define SFD_COND_MOVAVE_COUNT 62
// SfdAudioClock's fields of the same names, in microseconds
#define SFD_COND_AVERAGE_LIMIT 63
#define SFD_COND_EXCESS_LIMIT 64
#define SFD_COND_FIRST_OFFSET 65
#define SFD_COND_NEXT_OFFSET 66
// 1 to pause play while the streams run short
#define SFD_COND_AUTO_PAUSE 67
// how far the latest picture decoded lies ahead of the clock, in microseconds.
// play may pause below SFD_COND_PAUSE_MARGIN, and resumes at
// SFD_COND_RESUME_MARGIN
#define SFD_COND_PAUSE_MARGIN 68
#define SFD_COND_RESUME_MARGIN 69
// also resume when buffered video reaches this byte count or 80% of the stream
// capacity, whichever is smaller
#define SFD_COND_RESUME_BYTES 70
// 1 to take the clock's time at each vertical blank. nothing else in this build
// takes it, so at 0 it stands still
#define SFD_COND_VSYNC_CLOCK 71
// 1 synchronizes movie time to audio. the audio track takes the library setting
// at creation. the handle setting only determines whether SFD_COND_END_TRIGGER
// can remain SFD_END_BOTH
#define SFD_COND_AUDIO_CLOCK 72
// 1 to treat an open group's link as broken where no picture was decoded before
// the group. its pictures that need the group before it are then skipped
#define SFD_COND_OPEN_START_BROKEN 73
// 0 disables a callback. the following condition holds its object argument,
// except for SFD_COND_SIZE_CALLBACK, which receives its own function address
//
// call this function for each Sofdec header
// void (*)(void *object, const unsigned char *data, int size)
#define SFD_COND_HEADER_CALLBACK 75
#define SFD_COND_HEADER_OBJECT 76
// a void (*)(void *object, unsigned char *data, int size), told of the bytes
// from each sequence header to the end of the next slice's start code
#define SFD_COND_SEQUENCE_CALLBACK 77
#define SFD_COND_SEQUENCE_OBJECT 78
// 1 clears SFD_COND_VIDEO if audio is ready before any video arrives. the
// paired setting clears SFD_COND_AUDIO if video is ready before any audio
// arrives
#define SFD_COND_CLEAR_EMPTY_VIDEO 79
#define SFD_COND_CLEAR_EMPTY_AUDIO 80
#define SFD_COND_SYSTEM_CALLBACK 85 // an MpsSystemFunc
#define SFD_COND_SYSTEM_OBJECT 86
// the system track stores both in its MPS handle, where nothing reads them
#define SFD_COND_87 87
#define SFD_COND_88 88
#define SFD_COND_PACKET_CALLBACK 91 // an MpsPacketFunc
#define SFD_COND_PACKET_OBJECT 92
// the address and the size of a sequence header, for a stream that has given
// none yet. the video decodes it while the handle prepares
#define SFD_COND_SEQUENCE_DATA 93
#define SFD_COND_SEQUENCE_SIZE 94
// an int (*)(void *object, int width, int height), or 0. it returns nonzero to
// have the video skip a sequence of that size. object is always the function's
// own address
#define SFD_COND_SIZE_CALLBACK 95

// the kinds of pause
#define SFD_PAUSE_OFF 0
#define SFD_PAUSE_ON 1
#define SFD_PAUSE_STEP 2 // a step of one frame, while paused

// the calls down to SFD_Pause refuse a handle that isn't in use. a call whose
// comment gives no result returns 0. id must be below SFD_CONDITIONS

// set *value to a condition of sfd, or of the library for a null sfd
int SFD_GetCond(struct SfdHandle *sfd, int id, int *value);
// set the current value and the default restored by SFD_Stop. a null sfd
// updates the library and all active handles' current values, leaving their
// saved defaults unchanged. SFD_COND_VIDEO and SFD_COND_AUDIO can't enable a
// missing track
int SFD_SetCond(struct SfdHandle *sfd, int id, int value);
// SFD_SetCond of SFD_COND_AUDIO_CHANNEL
int SFD_SetAudioCh(struct SfdHandle *sfd, int ch);
// set the speed of the clock and the audio, in thousandths of normal
int SFD_SetSpeed(struct SfdHandle *sfd, int speed);
// track must be below SFD_TRACKS. set *handle to the first word of the track's
// work area, or null if it has none. the system, video and audio tracks store
// MPS, MPV and ADXT handles respectively
int SFD_GetTrHn(struct SfdHandle *sfd, int track, void **handle);
// have sfd prepare and then wait for SFD_Start. one already playing goes on.
// unlike SFD_Start, it doesn't have the server run sfd
int SFD_Standby(struct SfdHandle *sfd);
// pause sfd where on is 1, or resume it where on is 0. on must be one of them.
// pausing a handle already paused steps it a frame. it returns 0, or the audio
// output's error
int SFD_Pause(struct SfdHandle *sfd, int on);

// return sfd's SFD_STAT_, or its negative after an error. sfd must not be null:
// a handle that isn't in use is reported to the library, and read all the
// same
int SFD_GetHnStat(struct SfdHandle *sfd);

// the calls below don't check sfd, which must be in use

int SFSET_GetCond(struct SfdHandle *sfd, int id);
// set a condition of sfd as SFD_SetCond does, but leave its default
void SFSET_SetCond(struct SfdHandle *sfd, int id, int value);
int sfd_standby(struct SfdHandle *sfd); // SFD_Standby, without its check
// count an SFD_PAUSE_ in sfd->pauses. the clock and the audio output are told
// of the first pause, the last resume and each step of a playing handle. a
// handle that isn't asked to stand by or play tells them nothing. it returns 0,
// or the audio output's error
int sfd_pause_count(struct SfdHandle *sfd, int kind);

#ifdef __cplusplus
}
#endif

#endif
