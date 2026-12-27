#include <cri_adxf.h>
#include <cri_adxt.h>
#include <stdio.h>
#include "adx/mwerr.h"
#include "file/partition.h"
#include "file/root.h"
#include "sound/stream.h"
#include "sound/system/text.inc"

// world distances for a positioned stream. full volume below the minimum and
// constant attenuation beyond the maximum
#define STREAM_DISTANCE_MIN 1.0F
#define STREAM_DISTANCE_MAX 1000000000.0F

// the caches made where PARTITIONS_CACHED is set. nothing reads these, since
// WXCI finds the cache of a file by itself
WxFicCache *file_cache_spr;

WxFicCache *file_cache_media;

WxFicCache *file_cache_movie;

WxFicCache *file_cache_bgm;

// the root of the file names adx_setup_file_system is given
const char *adx_root;

WxFicCache *file_cache_sse;

static void adxt_error_ignore(void *obj, const char *msg)
{
}

void sound_system_start(LPDIRECTSOUND dsound)
{
    char path[128];
    char name[32];
    adx_dsound = dsound;
    if (!partitions.flags[PARTITIONS_SET_UP]) {
        return;
    }
    partitions.flags[PARTITIONS_SET_UP] = PARTITIONS_SET_UP_SOUND_STARTED;
    adx_root = "";
    adx_setup_file_system(&adx_root);
    if (partitions.flags[PARTITIONS_CACHED]) {
        root_path_join(path, FILE_CACHE_MOVIE_PATH_TEXT);
        file_cache_movie = adx_fic_create(path, ADX_FIC_ALL_LEVELS, 0, 0);
        root_path_join(path, FILE_CACHE_MEDIA_PATH_TEXT);
        file_cache_media = adx_fic_create(path, ADX_FIC_ALL_LEVELS, 0, 0);
        root_path_join(path, FILE_CACHE_BGM_PATH_TEXT);
        file_cache_bgm = adx_fic_create(path, ADX_FIC_TOP_LEVEL, 0, 0);
        root_path_join(path, FILE_CACHE_SSE_PATH_TEXT);
        file_cache_sse = adx_fic_create(path, ADX_FIC_TOP_LEVEL, 0, 0);
        root_path_join(path, FILE_CACHE_SPR_PATH_TEXT);
        file_cache_spr = adx_fic_create(path, ADX_FIC_TOP_LEVEL, 0, 0);
    }
    file_cache_unmade_2 = 0;
    file_cache_unmade_1 = 0;
    // @bug logic: adx_fic_disable_file ignores the null cache.
    // root_file_cache_open runs later, so files in partitions.uncached still
    // get cached
    for (int i = 0; partitions.flags[PARTITIONS_UNCACHED_COUNT] > i; i++) {
        adx_fic_disable_file(root_file_cache, partitions.uncached[i]);
    }
    adx_setup_sound(dsound);
    adx_setup_threads(0);
    ADXT_Init();
    for (int i = 0; partitions.flags[PARTITIONS_ARCHIVE_COUNT] > i; i++) {
        if (partitions.partitions[i] && archive_stays_on_disc_hook(i)) {
            sprintf(name, ARCHIVE_FILE_FORMAT_TEXT, archive_name_hook(i));
            root_path_join(path, name);
            partition_set_path(i, path);
        }
    }
    while (partitions_load_status != PARTITIONS_LOAD_IDLE) {
        partitions_load_step();
    }
    ADXT_EntryErrFunc(adxt_error_ignore, 0);
    for (int i = 0; i < SOUND_STREAMS; i++) {
        // @hack spelling: the stores are in this order, though the order of
        // SoundStream's members would set the same fields
        streams[i].player = 0;
        streams[i].sound = 0;
        streams[i].status = ADXT_STAT_STOP;
        streams[i].paused = 0;
        streams[i].kind = STREAM_KIND_SOUND;
        streams[i].request = STREAM_REQUEST_NONE;
        streams[i].volume_changed = 0;
        streams[i].placement = STREAM_UNPLACED;
        streams[i].min_distance = STREAM_DISTANCE_MIN;
        streams[i].max_distance = STREAM_DISTANCE_MAX;
    }
    unread_9c2870 = 0;
    unread_ad9ebc = 0;
    stream_mix_bins_set();
    stream_root = partitions.root;
    root_file_cache_open();
    track_retry_waiting = 0;
    track_retry_frames = 0;
}
