// refresh bump mapping parameters when binding or clearing a pixel shader

#include <string.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#define BUMP_ENV_STATES (D3DTSS_BUMPENVLOFFSET - D3DTSS_BUMPENVMAT00 + 1)

PushWord *bump_env_write(PushWord *put, D3DDevice *device)
{
    unsigned int stage = device->pixel_shader ? 1 : 0;
    for (unsigned int chip_stage = 1; chip_stage <= D3DTSS_MAXSTAGES - 1;
         chip_stage++) {
        put[0] =
            PUSH_COMMAND(NV097_SET_TEXTURE_SET_BUMP_ENV_MAT, BUMP_ENV_STATES) +
            chip_stage * TEXTURE_STAGE_STRIDE;
        memcpy((void *)&put[1], &D3D__TextureState[stage][D3DTSS_BUMPENVMAT00],
               BUMP_ENV_STATES * sizeof(unsigned int));
        put += 1 + BUMP_ENV_STATES;
        stage++;
    }
    return put;
}
