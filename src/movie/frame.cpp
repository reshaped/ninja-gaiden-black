#include <cri_mwsfd.h>
#include <d3d8.h>
#include <string.h>
#include "d3d8/format.h"
#include "d3d8/resource.h"
#include "movie/player.h"

// mwsfd_get_subtitle's cues, and whether any were due. nothing reads them
MwsfdSubtitle movie_cue;
int movie_cue_ready;

void movie_frame_to_texture(MwsfdFrmObj *frame)
{
    movie_texture_index ^= 1;
    D3DTexture *texture = &movie_textures[movie_texture_index];
    D3DResource_BlockUntilNotBusy(texture);
    unsigned int data, pitch, slice, format, size;
    texture_level_layout(texture, 0, 0, &data, &pitch, &slice, &format, &size);
    MWSFSFX_SetOutBufSize(movie_player, pitch, frame->height);
#ifdef NGB_ARM64
    mwsfsfx_convert_frame(movie_player, frame,
                          movie_texture_bases[movie_texture_index] +
                              (data & ~PHYSICAL_MAP));
#else
    mwsfsfx_convert_frame(movie_player, frame, data);
#endif
#ifdef NGB_ARM64
    __atomic_thread_fence(__ATOMIC_RELEASE);
#else
    // flush the converted pixels to memory before the GPU samples them
    //
    // @asm opcode: wbinvd
    // clang-format off
    __asm {
        wbinvd
    }
    // clang-format on
#endif
    movie_quad[1].u = (float)frame->width;
    movie_quad[2].v = (float)frame->height;
    movie_quad[3].u = (float)frame->width;
    movie_quad[3].v = (float)frame->height;
}

void movie_cue_take(void)
{
    if (movie_running) {
        mwsfd_set_subtitle_channel(movie_player, movie_cue_channel);
        memset(movie_cue_text, 0, sizeof(movie_cue_text));
        movie_cue_ready =
            mwsfd_get_subtitle(movie_player, movie_cue_text,
                               sizeof(movie_cue_text), &movie_cue) == 1;
    }
}
