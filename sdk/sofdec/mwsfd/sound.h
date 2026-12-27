// each player has two sound slots. each slot routes one movie audio channel to
// an output
#ifndef SOFDEC_MWSFD_SOUND_H
#define SOFDEC_MWSFD_SOUND_H
#include <sj.h>

#ifdef __cplusplus
extern "C" {
#endif

struct MwsfdHandle;

#define MWSFD_SOUND_KINDS 2 // number of output types
#define MWSFD_SOUNDS 2 // slots per player

// a null callback means this output does not support the operation
typedef struct MwsfdSoundFunctions {
    void *unk_0;
    void (*finish)(void); // called after the last sound is destroyed
    void *unk_8;
    void *unk_c;
    void (*destroy)(void *handle);
    void (*start)(void *handle, SJ_OBJ *sj); // play what comes into sj
    void (*stop)(void *handle);
    int (*get_stat)(void *handle);
    void *unk_20;
    void (*pause)(void *handle, int on);
    void (*set_volume)(void *handle, int volume);
    void *unk_2c;
    void (*link)(void *handle, int on);
} MwsfdSoundFunctions;

typedef struct MwsfdSoundKind {
    MwsfdSoundFunctions *funcs; // null until initialization
    int count; // active sounds
} MwsfdSoundKind;

typedef struct MwsfdSound {
    int used;
    int kind; // below MWSFD_SOUND_KINDS
    MwsfdSoundFunctions *funcs;
    int unk_c;
    int unk_10;
    SJ_OBJ *sj; // takes the channel's data from SFD
    int channel; // the movie's audio channel, from 0
    void *handle; // handle created by the output type
} MwsfdSound;

// call the matching function in funcs if the sound is in use and the callback
// exists. this build configures no output type, so these calls do nothing
void mwsfd_sound_start(MwsfdSound *sound);
void mwsfd_sound_stop(MwsfdSound *sound);
// what the kind's get_stat gives, or 0 where it isn't called
int mwsfd_sound_get_stat(MwsfdSound *sound);
void mwsfd_sound_pause(MwsfdSound *sound, int on);
void mwsfd_sound_set_volume(MwsfdSound *sound, int volume);
void mwsfd_sound_set_link(MwsfdSound *sound, int on);
// after rebuilding ply->sfd, stop the indexed sound, empty its SJ and reconnect
// the SFD audio channel to that SJ
void mwsfd_sound_relink(struct MwsfdHandle *ply, int index);
// wait for the idle thread, then stop sound and destroy its handle and SJ
void mwsfd_sound_destroy(MwsfdSound *sound);

#ifdef __cplusplus
}
#endif

#endif
