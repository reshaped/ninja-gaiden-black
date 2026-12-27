// Direct3D device lifetime, push buffer and cached GPU state
#ifndef D3D8_DEVICE_H
#define D3D8_DEVICE_H
#include <d3d8types.h>

#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/light.h"
#include "d3d8/push_buffer.h"
#include "d3d8/state.h"

struct MovieFrameHeader;
struct PixelShader;
struct VertexShader;

// the GPU writes this report at the end of a visibility test
typedef struct VisibilityReport {
    // the GPU report overwrites the device time recorded at the end of the test
    unsigned int time;
    unsigned int timestamp_high;
    unsigned int value; // the pixels counted
    unsigned int status; // REPORT_UNWRITTEN until the chip writes the report
} VisibilityReport;

#define REPORT_UNWRITTEN 0xffffffff

#define VISIBILITY_PAGE 256 // how many reports a page holds
#define VISIBILITY_PAGES 64

#define VERTEX_PROGRAM_SIZE 136 // the instructions the chip has room for

#define SCREEN_OFFSET_BIAS 0.53125F // pixels added to every screen offset

// a run of a vertex's words copied whole: inputs with no gap between them
typedef struct VertexCopy {
    unsigned int words;
    int skip; // gap in bytes between consecutive runs
} VertexCopy;

// the device's flags
// the DXT1 noise is on. that takes both D3DRS_DXT1NOISEENABLE and a render
// target of 32 bits a pixel
#define DEVICE_DXT1_NOISE 0x1
// the projection's last column is 0, 0, 0, 1
#define DEVICE_PLAIN_PROJECTION 0x2
// commands go to the device's recording, to be run later. nothing sets it
#define DEVICE_RECORDING 0x4
// D3DCREATE_PUREDEVICE: the device keeps no copies of chip state
#define DEVICE_PURE 0x10
// the combiners read the specular colour, so the chip keeps it on without
// D3DRS_SPECULARENABLE
#define DEVICE_COMBINER_SPECULAR 0x40
// a swap left out the chip's wait for the flip. D3DDevice_SetRenderTarget sends
// the wait once buffers[0] is the target again
#define DEVICE_FLIP_STALL_OWED 0x100
// D3DSCM_NORESERVEDCONSTANTS: viewport_write leaves out the viewport's offset
// and scale for a program, and for vertices already transformed
#define DEVICE_VIEWPORT_HELD 0x200
// a draw is under way, which no fence may split
#define DEVICE_FENCE_HELD 0x800
// defer a fence skipped by push_make_space until the end of the draw
#define DEVICE_FENCE_OWED 0x1000
// the chip is fed no more commands. push_kick_off counts every fence as passed
// and every swap as shown
#define DEVICE_NOT_FED 0x2000
// a swap copies the back buffer to the front through a filter, as the
// MultiSampleType or D3DSWAPEFFECT_COPY asks
#define DEVICE_SWAP_BY_COPY 0x4000
#define DEVICE_TARGET_MULTISAMPLED 0x8000
// the combiners use a bump operation. a change of them sends the stages and the
// texture modes again
#define DEVICE_COMBINER_BUMP 0x10000

// copy STAGE_FORMAT_BITS from the texture format, then replace
// STAGE_FORMAT_CODE_BIT5 with a flag indicating depth format
#define STAGE_FORMAT_BITS 0x20f4
#define STAGE_FORMAT_CODE_BIT5 0x2000 // bit 5 of the format's code
#define STAGE_FORMAT_DEPTH 0x40000000
#define STAGE_FORMAT_NONE 0x80000000 // the stage has no texture

// each clips_held bit tells viewport_write to send a pair of depth values
// unchanged. neither bit is set in this build
#define CLIP_HELD 0x1 // clip_min and clip_max
#define PROGRAM_CLIP_HELD 0x2 // program_clip_min and program_clip_max

// set transform index, a D3DTRANSFORMSTATETYPE, to a copy of matrix. the
// projection sets the device's w_near, w_far and scale_w too
void D3DDevice_SetTransform(unsigned int index, const D3DMATRIX *matrix);

// the device. there is one, d3d_device
struct D3DDevice {
    PushWord *put; // where the next command goes
    PushWord *limit; // make room before advancing put past this point
    unsigned int flags; // DEVICE_ bits
    unsigned int stage_formats[4]; // STAGE_FORMAT_ bits, by texture stage
    unsigned int index_base; // the vertex that index 0 draws
    // base vertex used for the last stream address update
    unsigned int base_vertex;
    PushWord *base; // the push buffer's first word
    PushWord *end; // the word past its last
    unsigned int time; // next fence time in TIME_PER_FENCE steps
    volatile unsigned int *done; // GPU writes fence times here
    unsigned int fence_last; // the newest fence's index in fences
    unsigned int fence_mask; // wraps an index of fences
    // the bytes of recorded buffers run since the last fence. past
    // push_buffer_kick_off_size, D3DDevice_RunPushBuffer writes a fence
    unsigned int run_bytes_since_fence;
    unsigned int wraps; // the times writing has gone back to base
    // byte offset of the last wrap. adding this to addresses at or below put
    // restores write order across the wrap
    unsigned int bytes_before_wrap;
    Fence *fences; // the ring push_make_space waits on
    // next free run index modulo DEVICE_RUNS
    unsigned int run_next;
    // the GPU deferred callback decrements this count as each chain finishes
    long runs_waiting;
    // ID of the last queued chain. a matching serial means the buffer has
    // already run in this chain and cannot join it again
    unsigned int run_serial;
    PushBufferRun *run_last; // last run in the chain
    PushWord *get; // last observed GPU read position
    // wrap count when the commands at get were written
    unsigned int get_wraps;
    // the last fences, each at time / TIME_PER_FENCE % RECENT_FENCES
    Fence recent[RECENT_FENCES];
    PushBufferRun runs[DEVICE_RUNS];
    PushBufferRecording *recording;
    unsigned int recorded_bytes; // bytes from completed recording passes
    unsigned int unk_76c;
    PushWord *recording_put; // put sent to the GPU during recording
    unsigned int stage_controls[4]; // each stage's texture control word
    struct PixelShader *pixel_shader; // null for none
    // bitwise OR of the last pixel shader's final combiner inputs. zero if the
    // shader had no final combiner
    unsigned int shader_final_inputs;
    // nonzero if the previous shader's texture modes need adjustment for the
    // bound formats
    unsigned int texture_mode_adjust;
    // last set by a pixel shader or D3DRS_PSTEXTUREMODES
    unsigned int texture_modes;
    struct VertexShader *vertex_shader;
    VertexShaderHandle vertex_shader_handle;
    unsigned int vertex_shader_address; // where its program starts
    D3DResource *index_buffer; // holding a reference, or null
    LightEntry *lights; // array of light_count entries
    unsigned int light_count;
    LightEntry *lights_on[LIGHT_SLOTS]; // by slot, null for a free one
    // two bits a slot: 0 free, 1 directional, 2 point, 3 spot
    unsigned int light_kinds;
    // the word last sent with NV097_SET_COLOR_MATERIAL
    unsigned int color_material;
    // pages of VISIBILITY_PAGE reports, each null until its first use
    VisibilityReport *reports[VISIBILITY_PAGES];
    // the debug monitor writes requests to movie_command and reads the reply
    // and movie_state in place
    volatile unsigned int movie_command;
    unsigned int movie_state; // capture or playback status
    // capture buffer, or a pointer to MovieStart or MovieVersionRequest
    // supplied by the debug monitor
    MovieFrameHeader *movie_frame;
    unsigned int unk_8e0;
    // the pixel shaders' constants, as D3DCOLORs
    unsigned int shader_constants[16];
    unsigned int unk_924[4];
    unsigned char *registers; // mapped GPU registers
    // references from the game, zero if no device exists
    unsigned int references;
    // projected w at depths zero and one. default to 0 and 1 if the third
    // matrix row provides neither
    float w_near;
    float w_far;
    float scale_w; // 1 / w_far
    float scale_z; // the largest value the depth buffer holds
    unsigned int depth_pitch; // the bytes of a row of the depth buffer
    // a bit for each stage with coordinates from normals or reflections
    unsigned int texgen_normal_stages;
    // render target dimensions in hardware pixels
    unsigned int clip_width;
    unsigned int clip_height;
    // the chip's pixels for each pixel of the viewport
    float scale_x;
    float scale_y;
    float line_scale; // the smaller of scale_x and scale_y
    float scale_log; // log2 of line_scale, added to each stage's LOD bias
    // render pixels in buffers[0] per display pixel in buffers[1]
    float target_scale_x;
    float target_scale_y;
    unsigned int pad_974[3];
    D3DMATRIX projection_viewport; // the projection times the viewport
    unsigned char unk_9c0[0x208];
    // how D3DDevice_DrawVerticesUP copies a vertex: vertex_words words in all,
    // from vertex_start bytes into it, in copy_count runs
    unsigned int vertex_words;
    unsigned int vertex_start;
    int last_skip; // the last run's skip, less the vertices' stride
    VertexCopy copies[16];
    unsigned int copy_count;
    unsigned int pad_c58[2];
    D3DMATRIX transforms[D3DTS_MAX];
    D3DVIEWPORT8 viewport;
    // screen offset in GPU pixels including SCREEN_OFFSET_BIAS
    float offset_x;
    float offset_y;
    D3DMATERIAL8 materials[2]; // for front faces, then for back faces
    // by stage, each holding a reference, or null
    D3DResource *textures[D3DTSS_MAXSTAGES];
    D3DResource *palettes[D3DTSS_MAXSTAGES];
    unsigned char unk_fa8[0x100];
    // the instructions D3DDevice_LoadVertexShader last loaded at each address.
    // a pure device keeps none
    unsigned int program[VERTEX_PROGRAM_SIZE][4];
    unsigned int constant_mode; // D3DSCM_96CONSTANTS or D3DSCM_192CONSTANTS
    D3DCOPYRECTSTATE copy_state;
    D3DCOPYRECTROPSTATE copy_rop_state;
    unsigned int multisample; // the MultiSampleType
    unsigned int swap_effect; // nothing reads it
    // the fences of the last two swaps, by swap_count & 1
    unsigned int swap_fences[2];
    unsigned char unk_197c[0x80];
    // if present, time_wait calls wait_callback with the wait flags before
    // waiting for wait_callback_time. the callback is never installed here
    void (*wait_callback)(unsigned int flags);
    unsigned int wait_callback_time;
    D3DSurface *render_target;
    D3DSurface *depth_buffer; // null for none
    // combined render target and depth format returned by surface_format_word
    unsigned int surface_format;
    unsigned int buffer_count;
    D3DSurface *buffers[3]; // buffers[0] is drawn to, and buffers[1] shown
    D3DSurface *depth_surface; // the depth buffer made with them, or null
    // surface storage for buffers and depth_surface
    D3DSurface surfaces[3];
    D3DSurface depth;
    // what frame_buffers_make allocated, or null. buffer_memory holds every
    // frame buffer, or with DEVICE_SWAP_BY_COPY buffers[0] alone. front_memory
    // then holds the others
    void *buffer_memory;
    void *front_memory;
    void *depth_memory;
    // own_targets_save keeps these four for own_targets_restore
    D3DSurface *saved_render_target;
    D3DSurface *saved_depth_buffer;
    D3DResource *saved_textures[D3DTSS_MAXSTAGES];
    D3DVIEWPORT8 saved_viewport;
    D3DTILE tiles[TILES];
    D3DRECT scissors[8];
    unsigned int scissor_count;
    unsigned int scissors_exclusive;
    // depth clipping range for fixed-function vertices
    float clip_min;
    float clip_max;
    // the same, for a program's vertices and those already transformed
    float program_clip_min;
    float program_clip_max;
    unsigned char clips_held; // CLIP_HELD and PROGRAM_CLIP_HELD
    unsigned char pad_1c19[3];
    unsigned int unk_1c1c; // always 0. the debug monitor can ask for it
    ChannelControl *channel;
    unsigned int pad_1c24;
    Gpu gpu;

    // the XDK's interface. each returns 0
    // @hack link: __forceinline replaces inline. with inline,
    // render_state_set_cached would call this function out of line, and draws
    // that take render_state_set_cached_inline would change
    static __forceinline int SetRenderState(D3DRENDERSTATETYPE state,
                                            unsigned int value)
    {
        D3DDevice_SetRenderState(state, value);
        return 0;
    }
    // @hack link: replacing __forceinline with inline leaves a call in
    // texture_stage_state_set_cached and changes the draw functions that use
    // texture_stage_state_set_cached_inline
    static __forceinline int
    SetTextureStageState(unsigned int stage, D3DTEXTURESTAGESTATETYPE state,
                         unsigned int value)
    {
        D3DDevice_SetTextureStageState(stage, state, value);
        return 0;
    }
    static int SetTransform(unsigned int index, const D3DMATRIX *matrix)
    {
        D3DDevice_SetTransform(index, matrix);
        return 0;
    }
};

// return whether the viewport lies half a pixel up and to the left
inline bool half_pixel_is_on(D3DDevice *device)
{
    return (device->flags & DEVICE_TARGET_MULTISAMPLED) &&
           D3D__RenderState[D3DRS_MULTISAMPLEANTIALIAS];
}

extern D3DDevice d3d_device;
// &d3d_device while the device exists, and null otherwise
extern D3DDevice *D3D__pDevice;

// wait until the chip has done all it was sent
inline void device_wait_all()
{
    time_wait(D3D__pDevice->time, TIME_WAIT_ALL);
}

extern unsigned int index_base; // cleared with the device's, and never read

// the video encoder's soft display filter as last sent. each _sent is 1 once
// its filter is sent, and 0 again once the display mode is set
extern unsigned int soft_display_filter;
extern unsigned int flicker_filter_sent;
extern unsigned int soft_display_filter_sent;

// request push_buffer_kick_off_size bytes and accept as little as half
inline PushWord *push_make_usual_space_inline()
{
    return push_make_space(push_buffer_kick_off_size / 2,
                           push_buffer_kick_off_size);
}

// return where the next commands go, with room for PUSH_MARGIN bytes of them.
// the caller moves device's put past what it writes
inline PushWord *push_begin(D3DDevice *device)
{
    PushWord *put = device->put;
    if (put >= device->limit) {
        put = push_make_usual_space_inline();
    }
    return put;
}

// return where the next commands go, with room for count words of them
inline PushWord *push_begin_words(unsigned int count)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = device->put;
    if (put + count >=
        device->limit + (PUSH_MARGIN - sizeof(PushWord)) / sizeof(PushWord)) {
        unsigned int wanted = push_buffer_kick_off_size;
        unsigned int needed = push_buffer_kick_off_size / 2;
        unsigned int bytes = count * sizeof(PushWord) + PUSH_MARGIN;
        if (bytes > needed) {
            needed = bytes;
        }
        if (bytes > wanted) {
            wanted = bytes;
        }
        put = push_make_space(needed, wanted);
    }
    return put;
}

// return whether the chip has yet to pass the fence for time
inline bool time_is_pending(D3DDevice *device, unsigned int time)
{
    unsigned int done = *device->done;
    return device->time - time < device->time - done;
}

// return whether the chip has commands left to read, or work under way
inline int gpu_is_busy()
{
    unsigned char *registers = D3D__pDevice->registers;
    if (register_read(registers, PFIFO_CACHE1_DMA_PUT) !=
        register_read(registers, PFIFO_CACHE1_DMA_GET)) {
        return 1;
    }
    return register_read(registers, PGRAPH_STATUS) != 0;
}

// bring the chip up for device, with the frame buffers and display mode that
// parameters asks for. it returns 0, or a failure below 0. after a failure the
// caller calls device_destroy, which may use the chip's registers before they
// are mapped. a failure of gpu_create isn't returned, and leaves the chip
// unstarted
long __stdcall device_hardware_init(D3DDevice *device,
                                    D3DPRESENT_PARAMETERS *parameters);
// wait for the chip, free all that device holds, and shut the chip down. the
// caller clears device and D3D__pDevice
void device_destroy(D3DDevice *device);
// create frame buffers, tiles and the depth buffer with BackBufferCount at most
// two. return zero or E_OUTOFMEMORY. on failure the caller runs
// frame_buffers_free, which also passes embedded surfaces to XMemFreeDefault
long __stdcall frame_buffers_make(D3DDevice *device,
                                  D3DPRESENT_PARAMETERS *parameters);
// free the frame buffers, and drop the render target and the depth buffer set.
// the screen goes blank, unless D3DDevice_PersistDisplay has kept a picture
void __stdcall frame_buffers_free(D3DDevice *device);

// answer the debug monitor's question id into out, which needs room for 1028
// bytes. it returns 0, or E_INVALIDARG for a question it doesn't know. a render
// state's number is not checked
long debug_state_query(unsigned int id, unsigned int *out);

// printf-style debugger output. messages over 259 characters trigger reads
// beyond the buffer. percent signs left in the output are interpreted a second
// time
void d3d_debug_print(const char *format, ...);

#endif
