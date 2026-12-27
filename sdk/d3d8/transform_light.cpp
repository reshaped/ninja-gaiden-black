// fixed-function transforms, viewport and lighting

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include <xbox.h>
#include "d3d8/device.h"
#include "d3d8/light.h"
#include "d3d8/math.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

static inline float length_squared(float x, float y, float z)
{
    return x * x + y * y + z * z;
}

// scale v to a length of 1
// @hack link: D3DDevice_SetLight would call an inline version out of line,
// hence __forceinline
static __forceinline void direction_normalize(D3DVECTOR *v)
{
    float scale = reciprocal_sqrt_inline(length_squared(v->x, v->y, v->z));
    v->x = scale * v->x;
    v->y = scale * v->y;
    v->z = scale * v->z;
}

// 1 / x, as 1 / sqrt(x * x) with x's sign
// @hack link: D3DDevice_SetLight would call an inline version out of line,
// hence __forceinline
static __forceinline float float_reciprocal(float x)
{
    float r = reciprocal_sqrt_inline(x * x);
    unsigned int bits =
        (*(unsigned int *)&x & 0x80000000) | *(unsigned int *)&r;
    return *(float *)&bits;
}

// the DIRTY_ bits each transform marks, by its D3DTRANSFORMSTATETYPE. the
// view marks every light slot's too
extern const unsigned int transform_dirty[D3DTS_MAX] = {
#include "d3d8/transform_light/transform_dirty.inc"
};

// w_near and w_far are the w of the points on the projection's axis that it
// takes to depths 0 and 1
void D3DDevice_SetTransform(unsigned int index, const D3DMATRIX *matrix)
{
    D3DDevice *device = D3D__pDevice;
    device->transforms[index] = *matrix;
    D3D__DirtyFlags |= transform_dirty[index];
    // @hack link: writing index != D3DTS_PROJECTION inside the if changes the
    // callers that inline the setter for another transform. the bool projection
    // names the test first
    bool projection = index == D3DTS_PROJECTION;
    if (!projection) {
        return;
    }
    if (matrix->m[2][2] == matrix->m[2][3] || matrix->m[2][2] == 0.0F) {
        device->w_near = 0.0F;
        device->w_far = 1.0F;
    } else {
        // @hack link: removing the parentheses around each quotient changes
        // world_line_draw, bubbles_draw, bubbles_draw_drift_first and
        // bubbles_draw_drift_second, which inline the setter
        device->w_near = matrix->m[3][3] -
                         (matrix->m[3][2] / matrix->m[2][2]) * matrix->m[2][3];
        device->w_far = ((matrix->m[3][3] - matrix->m[3][2]) /
                         (matrix->m[2][2] - matrix->m[2][3])) *
                            matrix->m[2][3] +
                        matrix->m[3][3];
    }
    device->scale_w = 1.0F / device->w_far;
    device->flags &= ~DEVICE_PLAIN_PROJECTION;
    if (matrix->m[0][3] == 0.0F && matrix->m[1][3] == 0.0F &&
        matrix->m[2][3] == 0.0F && matrix->m[3][3] == 1.0F) {
        device->flags |= DEVICE_PLAIN_PROJECTION;
    }
    viewport_matrix_update();
    passthrough_program_load(device);
}

// the viewport is kept within the front buffer while buffers[0] is drawn
// to, since buffers[0] is scaled to it
void __stdcall D3DDevice_SetViewport(const D3DVIEWPORT8 *viewport)
{
    D3DDevice *device = D3D__pDevice;
    if (viewport) {
        D3DSurface *target = device->render_target == device->buffers[0]
                                 ? device->buffers[1]
                                 : device->render_target;
        // @hack redundant: x and y clamp the viewport corner to at least 0, but
        // an unsigned corner is never below 0. viewport->X and viewport->Y
        // alone give the same values
        unsigned int x = viewport->X > 0 ? viewport->X : 0;
        unsigned int y = viewport->Y > 0 ? viewport->Y : 0;
        unsigned int right =
            viewport->X + viewport->Width < surface_width(target)
                ? viewport->X + viewport->Width
                : surface_width(target);
        unsigned int bottom =
            viewport->Y + viewport->Height < surface_height(target)
                ? viewport->Y + viewport->Height
                : surface_height(target);
        // @hack spelling: scaled_right and scaled_bottom hold the scaled edges
        // before rounding. each product could go straight into the
        // float_truncate argument
        float scaled_right = right * device->scale_x;
        if (float_truncate(scaled_right + 0.5F) > device->clip_width) {
            right = float_truncate(device->clip_width / device->scale_x);
        }
        float scaled_bottom = bottom * device->scale_y;
        if (float_truncate(scaled_bottom + 0.5F) > device->clip_height) {
            bottom = float_truncate(device->clip_height / device->scale_y);
        }
        device->viewport.X = x;
        device->viewport.Y = y;
        // @bug arithmetic: if right < x or bottom < y, unsigned subtraction
        // wraps the width or height to nearly 2^32 pixels. the viewport origin
        // can lie outside the target, or clipping can move an edge before the
        // origin
        device->viewport.Width = right - x;
        device->viewport.Height = bottom - y;
        device->viewport.MinZ = viewport->MinZ;
        device->viewport.MaxZ = viewport->MaxZ;
        D3D__DirtyFlags |= DIRTY_POINTS;
    }
    D3DDevice_SetScissors(0, 0, 0);
    viewport_matrix_update();
    PushWord *put = push_begin(device);
    device->put = viewport_write(put, device);
}

#define LIGHTS_MULTIPLE 16

// the width of a slot's field of light_kinds, and its mask
#define LIGHT_KIND_BITS 2
#define LIGHT_KIND_MASK 3

// slot's field of light_kinds for a light of type, a D3DLIGHTTYPE
static inline unsigned int light_kind_bits(unsigned int type, unsigned int slot)
{
    unsigned int kind = type;
    if (kind == D3DLIGHT_DIRECTIONAL) {
        kind = 0;
    }
    return (kind + 1) << (slot * LIGHT_KIND_BITS);
}

long __stdcall D3DDevice_SetLight(unsigned int index, const D3DLIGHT8 *light)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int count = device->light_count;
    if (index >= count) {
        unsigned int grown = (index + LIGHTS_MULTIPLE) & ~(LIGHTS_MULTIPLE - 1);
        LightEntry *lights = (LightEntry *)XMemAllocDefault(
            grown * sizeof(LightEntry),
            D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
        if (!lights) {
            return E_OUTOFMEMORY;
        }
#ifndef NGB_ARM64
        int moved = (char *)lights - (char *)device->lights;
#endif
        for (int i = 0; i < LIGHT_SLOTS; i++) {
            if (device->lights_on[i]) {
#ifdef NGB_ARM64
                device->lights_on[i] =
                    lights + (device->lights_on[i] - device->lights);
#else
                device->lights_on[i] =
                    (LightEntry *)((char *)device->lights_on[i] + moved);
#endif
            }
        }
#ifdef NGB_ARM64
        if (count)
#endif
            memcpy(lights, device->lights, count * sizeof(LightEntry));
        LightEntry *fresh = lights + count;
        unsigned int fresh_count = grown - count;
        memset(fresh, 0, fresh_count * sizeof(LightEntry));
        for (unsigned int i = 0; i < fresh_count; i++) {
            fresh[i].slot = LIGHT_NO_SLOT;
        }
        if (device->lights) {
            XMemFreeDefault(device->lights,
                            D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
        }
        device->light_count = grown;
        device->lights = lights;
    }
    LightEntry *entry = &device->lights[index];
    entry->light = *light;
    entry->flags |= LIGHT_SET | 0x2;
    if (entry->light.Type != D3DLIGHT_POINT) {
        entry->direction.x = -entry->light.Direction.x;
        entry->direction.y = -entry->light.Direction.y;
        entry->direction.z = -entry->light.Direction.z;
        direction_normalize(&entry->direction);
        if (entry->light.Type == D3DLIGHT_SPOT) {
            power_curve_fit(entry->light.Falloff, &entry->falloff_first,
                            &entry->falloff_second);
            entry->falloff_third =
                entry->falloff_first + 1.0F - entry->falloff_second;
            float inner = float_cosine(entry->light.Theta * 0.5F);
            float outer = float_cosine(entry->light.Phi * 0.5F);
            // outer and inner are cosines, so outer >= inner means the outer
            // cone is no wider. set outer to 0.999 * inner before dividing by
            // the difference
            if (outer >= inner) {
                outer = inner * 0.999F;
            }
            float scale = float_reciprocal(inner - outer);
            entry->cone_scale = scale;
            entry->cone_offset = -(scale * outer);
        }
    }
    unsigned int slot = entry->slot;
    if (slot != LIGHT_NO_SLOT) {
        D3D__DirtyFlags |= DIRTY_LIGHT_SLOT << slot;
        unsigned int kinds = device->light_kinds &
                             ~(LIGHT_KIND_MASK << (slot * LIGHT_KIND_BITS));
        device->light_kinds = light_kind_bits(entry->light.Type, slot) | kinds;
    }
    return 0;
}

long __stdcall D3DDevice_LightEnable(unsigned int index, int enable)
{
    D3DDevice *device = D3D__pDevice;
    if (index >= device->light_count ||
        !(device->lights[index].flags & LIGHT_SET)) {
        D3DLIGHT8 light;
        memset(&light, 0, sizeof(light));
        light.Type = D3DLIGHT_DIRECTIONAL;
        light.Direction.z = 1.0F;
        light.Diffuse.r = 1.0F;
        light.Diffuse.g = 1.0F;
        light.Diffuse.b = 1.0F;
        long result = D3DDevice_SetLight(index, &light);
        if (result) {
            return result;
        }
    }
    LightEntry *entry = &device->lights[index];
    entry->flags |= 0x4;
    unsigned int slot = entry->slot;
    if (enable) {
        if (slot == LIGHT_NO_SLOT) {
            unsigned int kinds = device->light_kinds;
            // @bug memory: the search has no LIGHT_SLOTS bound. with all slots
            // taken, lights_on[8] overwrites light_kinds before the next store
            // adds bits for a ninth slot. disabling that light clears
            // light_kinds and frees every slot. DIRTY_LIGHT_SLOT << 8 falls
            // outside DIRTY_LIGHT_SLOTS, so neither change reaches the chip
            // until another operation such as D3DSWAP_FINISH marks the lights
            // dirty
            slot = 0;
            for (unsigned int k = kinds; k & LIGHT_KIND_MASK;
                 k >>= LIGHT_KIND_BITS) {
                slot++;
            }
#ifdef NGB_ARM64
            if (slot >= LIGHT_SLOTS) {
                __builtin_trap();
            }
#endif
            D3D__DirtyFlags |= DIRTY_LIGHT_SLOT << slot;
            entry->slot = slot;
            device->lights_on[slot] = entry;
            device->light_kinds =
                light_kind_bits(entry->light.Type, slot) | kinds;
        }
    } else if (slot != LIGHT_NO_SLOT) {
        entry->slot = LIGHT_NO_SLOT;
        D3D__DirtyFlags |= DIRTY_LIGHT_SLOT << slot;
        device->lights_on[slot] = 0;
        device->light_kinds &= ~(LIGHT_KIND_MASK << (slot * LIGHT_KIND_BITS));
    }
    return 0;
}
