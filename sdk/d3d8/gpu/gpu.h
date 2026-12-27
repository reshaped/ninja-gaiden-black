// NV2A driver interface for startup, interrupts, display modes, page flips and
// shutdown
#ifndef D3D8_GPU_GPU_H
#define D3D8_GPU_GPU_H
#include <conio.h>
#include <d3d8types.h>
#include <xboxkrnl.h>

struct ChannelControl;

// the classes of DMA object
#define GPU_DMA_FROM_MEMORY 2
#define GPU_DMA_TO_MEMORY 3
#define GPU_DMA_IN_MEMORY 0x3d

#define GPU_CHANNELS 2
// the channel current while PFIFO starts and stops. it has no commands
#define GPU_IDLE_CHANNEL 1
#define GPU_NO_CHANNEL 2 // graphics_channel while PGRAPH holds no context
#define GPU_CHANNEL_STATE_SIZE 0x40 // the bytes of a channel in RAMFC
#define GPU_CONTEXT_INSTANCES 0x37f // the instances of a PGRAPH context
#define GPU_NO_ALARM (-1)
#define GPU_ALARM_RELATIVE 0
#define GPU_ALARM_ABSOLUTE 1
// the bits of av_mode that say how the mode shows its fields
#define GPU_MODE_KIND 0xc0000000
// GPU_FIELD_BIT is set during field 1 in this mode
#define GPU_MODE_KIND_FIELD_INVERTED 0x40000000
// the kind whose AV_FLAGS_INTERLACED modes are shown by field
#define GPU_MODE_KIND_INTERLACED_FIELDS 0x80000000
// the I/O port whose bit GPU_FIELD_BIT is 0 while the display shows field 1, in
// a mode of any other kind
#define GPU_FIELD_PORT 0x80c0
#define GPU_FIELD_BIT 5
// what gpu_error_report reports
#define GPU_ERROR_GRAPHICS 0
#define GPU_ERROR_FIFO 1
#define GPU_ERROR_SOFTWARE_METHOD 3

// clock frequency in Hz is crystal * multiplier / (1 << shift) / divider. a
// zero divider gives zero Hz
typedef struct GpuPll {
    unsigned int divider;
    unsigned int multiplier;
    unsigned int unk_8; // always 1
    unsigned int shift;
} GpuPll;

// a DMA object, through which the chip reaches a range of memory
typedef struct GpuDmaObject {
    unsigned int handle; // its key in RAMHT, the chip's table of objects
    unsigned short unk_4;
    unsigned short engine; // its engine in RAMHT, always 0
    unsigned int dma_class; // GPU_DMA_
    unsigned int instance;
} GpuDmaObject;

// a picture queued to show at a vertical blank
typedef struct GpuFlip {
    volatile unsigned int pending; // not 0 until it shows
    unsigned int vblank; // the vblank_count it shows at
    unsigned int address; // the picture's physical address
} GpuFlip;

typedef void (*GpuAlarmCallback)(void *context);

// the debug monitor holds a separate pointer to this part of Gpu
typedef struct GpuChannelMemory {
    unsigned int swap_count;
    // the DMA objects the chip draws and copies through, by instance
    unsigned int color_instance;
    unsigned int zeta_instance;
    unsigned int destination_instance;
    // one block in three parts of 8 words: memory, then notifies, then
    // copy_notifies. the D3DDevice's done points at memory too
    unsigned int *memory;
    unsigned int *copy_notifies;
    unsigned int *notifies;
} GpuChannelMemory;

// the driver's record of the chip, the D3DDevice's gpu
struct Gpu {
    unsigned char *registers; // the register window, null before gpu_create
    // the display mode last chosen
    unsigned int pitch; // the frame buffer's, in bytes
    unsigned int av_mode; // 0 without an AV pack
    unsigned int format; // the frame buffer's, a linear D3DFORMAT
    unsigned int instance_memory; // where the instance memory claimed starts
    KINTERRUPT interrupt;
    KDPC dpc; // runs gpu_dpc
    unsigned int ready; // 1 once gpu_isr may serve interrupts
    // not 0 from gpu_isr's reading of the field until gpu_dpc ends
    unsigned int field_read;
    unsigned int device_id; // the PCI device id, its low two bits cleared
    unsigned int pfb_cstatus;
    unsigned int memory_type; // 2 for SDR memory, 3 for DDR
    unsigned int interrupt_enable; // PMC_INTR_EN_0 while interrupts are on
    unsigned int unk_b8;
    unsigned int crystal; // hertz
    unsigned int revision;
    // memory, display and core clocks
    unsigned int pll_frequencies[3]; // hertz
    GpuPll plls[3];
    unsigned int channel; // the channel that reads the push buffer
    unsigned int dma_channels; // the channels that read by DMA, a bit each
    unsigned int channels_started; // a bit each
    unsigned int channel_instance; // the same as channel_instances[channel]
    unsigned int unk_110; // set to 0. nothing reads it
    unsigned int unk_114;
    unsigned int unk_118; // set to 0. nothing reads it
    unsigned int fifo_interrupt_enable; // PFIFO_INTR_EN_0
    unsigned int fifo_delay;
    unsigned int unk_124; // set to 0x800000. nothing reads it
    // RAMFC's offset in the register window. it keeps the PFIFO state of each
    // channel that isn't current, GPU_CHANNEL_STATE_SIZE bytes a channel
    unsigned int ramfc;
    unsigned int unk_12c; // the offset where RAMFC ends. nothing reads it
    unsigned int ramht; // RAMHT's offset in the register window
    // the channel whose context PGRAPH holds, or GPU_NO_CHANNEL
    unsigned int graphics_channel;
    // the first instance of each channel's PGRAPH context
    unsigned int channel_instances[GPU_CHANNELS];
    // the instance of PGRAPH's copy of channel_instances
    unsigned int channel_table;
    // nonzero to reset PGRAPH each time this channel becomes active
    unsigned int graphics_reset[GPU_CHANNELS];
    // what gpu_create found in PFB_CFG0, PFB_CFG1, PMC_ENABLE and
    // PMC_INTR_EN_0, for gpu_shut_down to put back
    unsigned int saved_pfb_cfg0;
    unsigned int saved_pfb_cfg1;
    unsigned int saved_pmc_enable;
    unsigned int saved_pmc_interrupt_enable;
    unsigned int unk_15c;
    unsigned int next_instance; // the next free instance
    HAL_SHUTDOWN_REGISTRATION shutdown;
    // the flips waiting to show. flip n is flips[n & 1]
    GpuFlip flips[2];
    D3DSWAPCALLBACK swap_callback; // null, or called as each flip is queued
    D3DVBLANKCALLBACK vblank_callback; // null, or called at each blank
    KEVENT blank_event; // set at each blank
    KEVENT fence_event; // set at each fence made to interrupt
    unsigned int mode_flags; // AV_FLAGS_ of the mode last chosen
    unsigned int mode_pending; // not 0 until a swap sets that mode
    unsigned int flip_count; // the flips shown
    // the blanks served. a swap that sets a mode can add 1
    unsigned int vblank_count;
    // the blank the next flip is due at. when that blank shows no flip,
    // gpu_vblank reports D3DVBLANK_SWAPMISSED and makes the next blank due
    unsigned int due_vblank;
    unsigned int queued_vblank; // the blank the last flip queued shows at
    unsigned int queued_count; // the flips queued
    unsigned int field; // the field the display shows, 0 or 1
    // the processor's cycles between the last two blanks, or 0 before two
    unsigned int blank_cycles;
    unsigned int blank_time; // TimeStamp at the last blank, or 0 before one
    // flip n loads ramps[n & 1] if ramp_pending[n & 1] is set
    D3DGAMMARAMP ramps[2];
    unsigned int ramp_pending[2];
    unsigned int ramp; // the ramp set last
    unsigned int unk_7e8;
    unsigned int pgraph_debug[11]; // PGRAPH_DEBUG_0 to PGRAPH_DEBUG_10
    unsigned int alarm_enabled; // not 0 while PTIMER may interrupt
    unsigned int pad_81c;
    // the nanoseconds between the frames PTIMER paces, or 0 while the display's
    // blanks pace them
    unsigned __int64 frame_period;
    unsigned __int64 frame_time; // PTIMER's count at the next paced frame
    // PTIMER's count at each alarm, or 0 for an alarm that isn't set
    unsigned __int64 alarms[2];
    // the index of the alarm served next, or GPU_NO_ALARM before any is set
    int alarm;
    // the index of the alarm set with GPU_ALARM_RELATIVE, or GPU_NO_ALARM
    int relative_alarm;
    // null, or called once at the relative alarm
    GpuAlarmCallback alarm_callback;
    void *alarm_context;
    GpuChannelMemory channel_memory;
    unsigned int unk_86c[3];
    // @hack spelling: five member functions instead of functions that take the
    // Gpu. TimeStamp reads nothing from the Gpu and needs no Gpu argument.
    // TimeStamp returns the low word of the processor's cycle count
    unsigned int TimeStamp();
    // serve PGRAPH's interrupt, and return PGRAPH_INTR, which is not 0 while
    // PGRAPH has more. PGRAPH_FIFO is 1 when it returns
    unsigned int GraphicsInterrupt();
    // service PGRAPH and vertical blank interrupts until PGRAPH is idle
    void ServiceGraphics();
    // give PGRAPH to channel, and save the context of any other that held it.
    // this can leave PGRAPH_FIFO 0, so the caller sets it to 1 after.
    // GPU_NO_CHANNEL takes PGRAPH from the channel that held it, and leaves
    // PGRAPH_FIFO 1
    void SetGraphicsChannel(unsigned int channel);
    // save the PGRAPH context for this channel unless channel is GPU_NO_CHANNEL
    void SaveGraphicsChannel(unsigned int channel);
};

// take count instances, and return the first
inline unsigned int gpu_instances_take(Gpu *gpu, unsigned int count)
{
    unsigned int instance = gpu->next_instance;
    gpu->next_instance = instance + count;
    return instance;
}

// set field to the field the display shows
// @hack link: plain inline would leave a call in gpu_isr, so this uses
// __forceinline
// @hack redundant: stores field before testing the kind instead of storing it
// once after the test
__forceinline void gpu_field_read(Gpu *gpu)
{
    unsigned int field = ~(_inp(GPU_FIELD_PORT) >> GPU_FIELD_BIT) & 1;
    gpu->field = field;
    if ((gpu->av_mode & GPU_MODE_KIND) == GPU_MODE_KIND_FIELD_INVERTED) {
        gpu->field = field == 0;
    }
}

extern unsigned int display_start; // the address of the picture shown
// AV_QUERY_AV_CAPABILITIES' answer, or 0 until it is asked
extern unsigned long cached_av_capabilities;

// clear all fields except channel_memory before startup. return 1 on success.
// if interrupt registration fails, return 0 with the registers mapped and the
// GPU stopped
int gpu_create(Gpu *gpu);
// wait until the chip has read every command, and shut it down. the screen goes
// blank, unless D3DDevice_PersistDisplay kept a picture for it
void gpu_shut_down(Gpu *gpu);
// the kernel calls this at shutdown. registration is the shutdown field of a
// Gpu. it turns the interrupts off and shuts the chip down
void __stdcall gpu_shutdown_notify(HAL_SHUTDOWN_REGISTRATION *registration);

// gpu_create's steps, in order. each returns 1
int gpu_map_registers(Gpu *gpu);
int gpu_read_identity(Gpu *gpu);
// claim instance memory and reset the units. PGRAPH then holds no channel
int gpu_start_units(Gpu *gpu);
// start PGRAPH and PFIFO, and turn the interrupts on. gpu_isr ignores them
// unless ready is set first. PTIMER counts from 0, with no alarm set
int gpu_start_engines(Gpu *gpu);

// gpu_start_units' steps, in order

// keep PMC_ENABLE and PMC_INTR_EN_0, turn every unit on and read the clocks
void gpu_pmc_init(Gpu *gpu);
// keep PFB's configuration, then claim and clear instance memory. it lays out
// ramht, ramfc and channel_table
void gpu_instance_memory_init(Gpu *gpu);
void gpu_crtc_init(Gpu *gpu);
void gpu_overlays_reset(Gpu *gpu);
// give PGRAPH an empty channel_table
void gpu_context_table_init(Gpu *gpu);
void gpu_fifo_reset(Gpu *gpu);

// gpu_start_engines' steps, in order

// reset PGRAPH, and give it PFB's tiles and graphics_channel's context
void gpu_graphics_init(Gpu *gpu);
// start PFIFO on GPU_IDLE_CHANNEL. PFIFO_CACHES is left 0
void gpu_fifo_start(Gpu *gpu);

// make a DMA object over the limit + 1 bytes from address. it fills in *object,
// whose handle the caller enters in RAMHT, and returns 1
int __stdcall gpu_dma_object_create(Gpu *gpu, GpuDmaObject *object,
                                    unsigned int handle, unsigned int dma_class,
                                    unsigned int address, unsigned int limit);
// start channel 0, which reads the push buffer through object, and give its
// control in *channel. its put and get start at offset 0, so a jump to the push
// buffer must be there before put moves. it returns 1
int __stdcall gpu_channel_create(Gpu *gpu, GpuDmaObject *object,
                                 ChannelControl **channel);
// give the PGRAPH context gpu_channel_create made its default state
void gpu_graphics_context_init(Gpu *gpu);
// switch PFIFO to channel and save the previous channel state in RAMFC
void __stdcall gpu_fifo_channel_switch(Gpu *gpu, unsigned int channel);
// start the channel at offset zero with a cleared PGRAPH context. PFIFO clamps
// the fetch trigger to 8 through 256 bytes and the fetch size to 32 through 256
// bytes. requests cannot exceed 15
void __stdcall gpu_fifo_channel_start(Gpu *gpu, unsigned int requests,
                                      unsigned int trigger, unsigned int size,
                                      GpuDmaObject *object);

// set tile index, which is below TILES. memory is a physical address, and the
// rest are a D3DTILE's fields. this and gpu_tile_clear wait until PFIFO has
// read every command, and return 1
int __stdcall gpu_tile_set(Gpu *gpu, unsigned int index, unsigned int memory,
                           unsigned int size, unsigned int pitch,
                           unsigned int flags, unsigned int tag,
                           unsigned int z_offset);
// clear tile index, and for a nonzero z_offset the depth compression offset
int __stdcall gpu_tile_clear(Gpu *gpu, unsigned int index,
                             unsigned int z_offset);

// set an alarm. with GPU_ALARM_RELATIVE, it is time nanoseconds from now. with
// GPU_ALARM_ABSOLUTE, it is when PTIMER's count reaches time. it replaces the
// last alarm of its kind. the relative one calls alarm_callback, and the
// absolute one shows a paced frame
void __stdcall gpu_alarm_set(Gpu *gpu, unsigned __int64 time, int absolute);
// the chip's interrupt routine. context is the Gpu. it returns 1 once it has
// turned the interrupts off and queued gpu_dpc, or 0 when the interrupt can't
// be the chip's. at a blank of a mode shown by field, it first points the
// display at the picture for the field it now shows
unsigned char __stdcall gpu_isr(KINTERRUPT *interrupt, void *context);
// serve gpu_isr's interrupts, and turn them on again. context is the Gpu
void __stdcall gpu_dpc(KDPC *dpc, void *context, void *argument_1,
                       void *argument_2);

// these three serve a unit's interrupt, and return not 0 while the unit has
// more. only gpu_fifo_interrupt can have more

// count a blank, show the flips due and call vblank_callback. while PTIMER
// paces the frames, each of its frames is a blank. the display's own blanks
// then count only while the driver waits for the chip
int gpu_vblank(Gpu *gpu);
// serve the alarms that are due
int gpu_timer_interrupt(Gpu *gpu);
// report an error in the push buffer and skip the word PFIFO stopped at. where
// PFIFO has suspended the channel, wait for CACHE1 to empty and let the channel
// read on, unless PFIFO interrupts first
unsigned int __stdcall gpu_fifo_interrupt(Gpu *gpu);
// print an error of type GPU_ERROR_ and break into the debugger. source, method
// and data are PGRAPH's, or 0
void __stdcall gpu_error_report(int type, unsigned int source,
                                unsigned int method, unsigned int data);

// show the flips due at vblank_count, each with its gamma ramp, and return how
// many there were
int gpu_flips_show(Gpu *gpu);
// point the display at the picture at address, for the field it shows. nothing
// changes while a mode is pending
void gpu_display_start_set(Gpu *gpu, unsigned int address);
void gpu_gamma_ramp_load(Gpu *gpu, const D3DGAMMARAMP *ramp);
// configure the RAMDAC for the three modes that require it unless
// XboxHardwareInfo disables the adjustment
void gpu_mode_register_set(Gpu *gpu);
// select a display mode for the next swap using width, height, D3DPRESENTFLAG_
// flags, AV pack, television and console settings. refresh selects 50 or 60 Hz.
// other values accept either rate. return zero on success. if no mode fits,
// keep the previous selection and return E_FAIL.
//
// D3DPRESENTFLAG_EMULATE_REFRESH_RATE selects a 50 Hz mode for a 60 Hz request
// or vice versa if the settings allow it. PTIMER paces frames at the requested
// rate until the next gpu_create, even after E_FAIL
long __stdcall gpu_display_mode_set(Gpu *gpu, unsigned int width,
                                    unsigned int height, unsigned int refresh,
                                    unsigned int flags, unsigned int format,
                                    unsigned int pitch);

#endif
