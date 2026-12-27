// Direct3D types and constants under their XDK names
#ifndef D3D8TYPES_H
#define D3D8TYPES_H
#include <winerror.h>

// odd handles carry a live VertexShader address plus one. even values
// remain the original 32-bit vertex formats
#ifdef NGB_ARM64
typedef __UINTPTR_TYPE__ VertexShaderHandle;
#else
typedef unsigned int VertexShaderHandle;
#endif

// alpha, red, green and blue, from the top byte down
typedef unsigned int D3DCOLOR;
#define D3DCOLOR_ARGB(a, r, g, b)                                              \
    ((D3DCOLOR)((((a) & 0xff) << 24) | (((r) & 0xff) << 16) |                  \
                (((g) & 0xff) << 8) | ((b) & 0xff)))

typedef struct D3DVECTOR {
    float x;
    float y;
    float z;
} D3DVECTOR;

// 0 to 1 in each, for a colour that is shown
typedef struct D3DCOLORVALUE {
    float r;
    float g;
    float b;
    float a;
} D3DCOLORVALUE;

// multiply a point as a row vector by the matrix on the right
typedef struct D3DMATRIX {
    union {
        struct {
            float _11, _12, _13, _14;
            float _21, _22, _23, _24;
            float _31, _32, _33, _34;
            float _41, _42, _43, _44;
        };
        float m[4][4];
    };
} D3DMATRIX;

// in pixels, up to x2 and y2 but not including them
typedef struct D3DRECT {
    long x1;
    long y1;
    long x2;
    long y2;
} D3DRECT;

typedef struct POINT {
    long x;
    long y;
} POINT;

// the part of the target drawn to, and the depths that z of 0 and 1 become
typedef struct D3DVIEWPORT8 {
    unsigned int X;
    unsigned int Y;
    unsigned int Width;
    unsigned int Height;
    float MinZ;
    float MaxZ;
} D3DVIEWPORT8;

typedef struct D3DMATERIAL8 {
    union {
        struct {
            D3DCOLORVALUE Diffuse;
            D3DCOLORVALUE Ambient;
            D3DCOLORVALUE Specular;
            D3DCOLORVALUE Emissive;
        };
        float colors[4][4]; // the four above, in order
    };
    float Power;
} D3DMATERIAL8;

typedef enum D3DLIGHTTYPE {
    D3DLIGHT_POINT = 1,
    D3DLIGHT_SPOT = 2,
    D3DLIGHT_DIRECTIONAL = 3
} D3DLIGHTTYPE;

typedef struct D3DLIGHT8 {
    unsigned int Type; // a D3DLIGHTTYPE
    D3DCOLORVALUE Diffuse;
    D3DCOLORVALUE Specular;
    D3DCOLORVALUE Ambient;
    D3DVECTOR Position;
    D3DVECTOR Direction;
    float Range;
    float Falloff;
    float Attenuation[3]; // constant, linear and quadratic
    float Theta; // a spot's inner cone in radians, and its outer
    float Phi;
} D3DLIGHT8;

typedef struct D3DGAMMARAMP {
    unsigned char red[256];
    unsigned char green[256];
    unsigned char blue[256];
} D3DGAMMARAMP;

// only D3DSGR_IMMEDIATE has an effect in D3DDevice_SetGammaRamp
#define D3DSGR_CALIBRATE 1
#define D3DSGR_IMMEDIATE 2

// the frame buffers to make, and the display mode to show them in
typedef struct D3DPRESENT_PARAMETERS {
    int BackBufferWidth;
    int BackBufferHeight;
    int BackBufferFormat; // a D3DFORMAT
    unsigned int BackBufferCount; // 1 or 2. 0 counts as 1
    unsigned int MultiSampleType; // a D3DMULTISAMPLE_, or 0 for none
    int SwapEffect; // a D3DSWAPEFFECT_
    void *hDeviceWindow;
    int Windowed;
    int EnableAutoDepthStencil;
    int AutoDepthStencilFormat; // a D3DFORMAT
    unsigned int Flags; // D3DPRESENTFLAG_ bits
    int FullScreen_RefreshRateInHz;
    int FullScreen_PresentationInterval; // a D3DPRESENT_INTERVAL_
    // the caller's own buffers to use instead, front buffer included, or null
    // to have Direct3D make them all
    struct D3DSurface *BufferSurfaces[3];
    struct D3DSurface *DepthStencilSurface;
} D3DPRESENT_PARAMETERS;

// the display mode to ask for
#define D3DPRESENTFLAG_WIDESCREEN 0x10
#define D3DPRESENTFLAG_INTERLACED 0x20
#define D3DPRESENTFLAG_PROGRESSIVE 0x40
#define D3DPRESENTFLAG_FIELD 0x80
#define D3DPRESENTFLAG_10X11PIXELASPECTRATIO 0x100
// pace the frames with the chip's timer. a later D3DDevice_Reset without this
// doesn't stop the timer
#define D3DPRESENTFLAG_EMULATE_REFRESH_RATE 0x200

// the vertical blanks from one flip to the next. a late flip waits for the next
// blank, unless D3DPRESENT_INTERVAL_IMMEDIATE is set too
#define D3DPRESENT_INTERVAL_DEFAULT 0 // as D3DPRESENT_INTERVAL_ONE
#define D3DPRESENT_INTERVAL_ONE 0x1
#define D3DPRESENT_INTERVAL_TWO 0x2
#define D3DPRESENT_INTERVAL_THREE 0x4
#define D3DPRESENT_INTERVAL_IMMEDIATE 0x80000000

#define D3DSWAPEFFECT_DISCARD 1
#define D3DSWAPEFFECT_COPY 3 // copy the back buffer to the front, filtered

#define D3DMULTISAMPLE_NONE 0x11 // one sample a pixel
// optional render format override for BackBufferFormat
#define D3DMULTISAMPLE_PREFILTER_FORMAT_X1R5G5B5 0x10000
#define D3DMULTISAMPLE_PREFILTER_FORMAT_R5G6B5 0x20000
#define D3DMULTISAMPLE_PREFILTER_FORMAT_X8R8G8B8 0x30000
#define D3DMULTISAMPLE_PREFILTER_FORMAT_A8R8G8B8 0x40000

// the samples a pixel, for D3DRS_MULTISAMPLEMODE
#define D3DMULTISAMPLEMODE_1X 0
#define D3DMULTISAMPLEMODE_2X 1
#define D3DMULTISAMPLEMODE_4X 2

typedef struct D3DSURFACE_DESC {
    unsigned int Format; // a D3DFORMAT
    int Type; // a D3DRESOURCETYPE
    unsigned int Usage; // D3DUSAGE_ bits
    unsigned int Size; // the bytes of one slice
    unsigned int MultiSampleType;
    unsigned int Width;
    unsigned int Height;
} D3DSURFACE_DESC;

// for D3DSURFACE_DESC.Usage
#define D3DUSAGE_RENDERTARGET 0x1
#define D3DUSAGE_DEPTHSTENCIL 0x2

// one of the eight regions of memory that the chip can tile
typedef struct D3DTILE {
    unsigned int Flags; // D3DTILE_FLAGS_ bits
    void *pMemory;
    unsigned int Size;
    unsigned int Pitch; // the bytes of a row
    // like ZOffset, used only with D3DTILE_FLAGS_ZCOMPRESS
    unsigned int ZStartTag;
    unsigned int ZOffset;
} D3DTILE;

// pMemory and Size are each a multiple of this, in bytes
#define D3DTILE_ALIGNMENT 0x4000

#define D3DTILE_FLAGS_ZBUFFER 0x1 // the tile holds a depth buffer
// its depths take 32 bits a pixel, not 16
#define D3DTILE_FLAGS_Z32BITS 0x4000000
// the chip compresses its depths
#define D3DTILE_FLAGS_ZCOMPRESS 0x80000000

// how D3DDevice_CopyRects copies
typedef struct D3DCOPYRECTSTATE {
    unsigned int ColorFormat; // blit format, zero for source format
    unsigned int Operation; // nothing reads it
    unsigned int unk_8[6];
} D3DCOPYRECTSTATE;

// kept by the device, and read by nothing
typedef struct D3DCOPYRECTROPSTATE {
    unsigned int unk_0[8];
} D3DCOPYRECTROPSTATE;

typedef struct D3DVBLANKDATA {
    unsigned int VBlank; // the blanks so far
    unsigned int Swap; // the flips shown so far
    unsigned int Flags; // D3DVBLANK_ bits
} D3DVBLANKDATA;

#define D3DVBLANK_SWAPDONE 0x1 // a flip was shown at this blank
#define D3DVBLANK_SWAPMISSED 0x2 // one was due, but not ready

typedef struct D3DSWAPDATA {
    unsigned int Swap; // the swaps queued so far
    unsigned int SwapVBlank; // the blank this one will show at
    unsigned int MissedVBlanks; // the blanks it came too late for
    unsigned int TimeUntilSwapVBlank; // CPU cycles, like TimeBetweenSwapVBlanks
    unsigned int TimeBetweenSwapVBlanks;
} D3DSWAPDATA;

// called at each vertical blank, and as each swap is queued. both run in a
// deferred call, where they must not wait
typedef void (*D3DVBLANKCALLBACK)(D3DVBLANKDATA *data);
typedef void (*D3DSWAPCALLBACK)(D3DSWAPDATA *data);

// what every resource starts with
struct D3DResource {
    unsigned int Common; // D3DCOMMON_ fields
    // physical address except for index buffers, push buffers and fixups, which
    // use CPU addresses
    unsigned int Data;
    unsigned int Lock; // the device's time at the chip's last use, or 0
};

#define D3DCOMMON_REFCOUNT_MASK 0xffff // the references the game holds
#define D3DCOMMON_TYPE_MASK 0x70000
#define D3DCOMMON_TYPE_VERTEXBUFFER 0x00000
#define D3DCOMMON_TYPE_INDEXBUFFER 0x10000
#define D3DCOMMON_TYPE_PUSHBUFFER 0x20000
#define D3DCOMMON_TYPE_PALETTE 0x30000
#define D3DCOMMON_TYPE_TEXTURE 0x40000
#define D3DCOMMON_TYPE_SURFACE 0x50000
#define D3DCOMMON_TYPE_FIXUP 0x60000
#define D3DCOMMON_INTREFCOUNT_MASK 0x780000 // those Direct3D holds
#define D3DCOMMON_INTREFCOUNT_1 0x80000
#define D3DCOMMON_D3DCREATED 0x1000000 // Direct3D allocated it
#define D3DSURFACE_OWNSMEMORY 0x80000000 // destroying it frees Data too
// with this flag, the device copies commands into its own push buffer for
// execution. otherwise it jumps into this buffer
#define D3DPUSHBUFFER_RUN_USING_CPU_COPY 0x80000000

// the fields of a texture's Format and Size
#define D3DFORMAT_DMACHANNEL_A 0x1
#define D3DFORMAT_CUBEMAP 0x4
#define D3DFORMAT_BORDERSOURCE_COLOR 0x8
#define D3DFORMAT_DIMENSION_MASK 0xf0
#define D3DFORMAT_DIMENSION_SHIFT 4
#define D3DFORMAT_FORMAT_MASK 0xff00
#define D3DFORMAT_FORMAT_SHIFT 8
#define D3DFORMAT_MIPMAP_MASK 0xf0000
#define D3DFORMAT_MIPMAP_SHIFT 16
#define D3DFORMAT_USIZE_MASK 0xf00000
#define D3DFORMAT_USIZE_SHIFT 20
#define D3DFORMAT_VSIZE_MASK 0xf000000
#define D3DFORMAT_VSIZE_SHIFT 24
#define D3DFORMAT_PSIZE_MASK 0xf0000000
#define D3DFORMAT_PSIZE_SHIFT 28
#define D3DSIZE_WIDTH_MASK 0xfff
#define D3DSIZE_HEIGHT_MASK 0xfff000
#define D3DSIZE_HEIGHT_SHIFT 12
#define D3DSIZE_PITCH_MASK 0xff000000
#define D3DSIZE_PITCH_SHIFT 24

// in bytes
#define D3DTEXTURE_PITCH_ALIGNMENT 64
#define D3DTEXTURE_CUBEFACE_ALIGNMENT 128

// for the top two bits of a palette's Common
typedef enum D3DPALETTESIZE {
    D3DPALETTE_256 = 0,
    D3DPALETTE_128 = 1,
    D3DPALETTE_64 = 2,
    D3DPALETTE_32 = 3
} D3DPALETTESIZE;
#define D3DPALETTE_COMMON_PALETTESIZE_MASK 0xc0000000
#define D3DPALETTE_COMMON_PALETTESIZE_SHIFT 30

#ifdef __cplusplus

// Size == 0 indicates a swizzled or compressed texture with dimensions encoded
// in Format as powers of two. linear textures store width minus one, height
// minus one and pitch in 64-byte units minus one in Size
struct D3DBaseTexture : D3DResource {
    unsigned int Format;
    unsigned int Size;
};

struct D3DTexture : D3DBaseTexture {
};

// a level of a texture, or a buffer of its own
struct D3DSurface : D3DResource {
    unsigned int Format;
    unsigned int Size;
    D3DResource *Parent; // the texture it holds a reference to, or null
};

struct D3DVertexBuffer : D3DResource {
};

struct D3DIndexBuffer : D3DResource {
};

// commands recorded to run later
struct D3DPushBuffer : D3DResource {
    unsigned int Size; // bytes including the final jump back
    unsigned int AllocationSize;
    unsigned int serial; // the device's run_serial at its last run
};

// push buffer patches start at Data + Run. each patch consists of a byte count,
// a destination offset and the replacement bytes. a count of 0xffffffff ends
// the list
struct D3DFixup : D3DResource {
    unsigned int Run;
};

#endif

// a pixel shader, as the words of the chip's register combiners
typedef struct D3DPIXELSHADERDEF {
    unsigned int PSAlphaInputs[8];
    unsigned int PSFinalCombinerInputsABCD;
    unsigned int PSFinalCombinerInputsEFG;
    unsigned int PSConstant0[8];
    unsigned int PSConstant1[8];
    unsigned int PSAlphaOutputs[8];
    unsigned int PSRGBInputs[8];
    unsigned int PSCompareMode;
    unsigned int PSFinalCombinerConstant0;
    unsigned int PSFinalCombinerConstant1;
    unsigned int PSRGBOutputs[8];
    unsigned int PSCombinerCount;
    unsigned int PSTextureModes; // sent as D3DRS_PSTEXTUREMODES
    unsigned int PSDotMapping;
    unsigned int PSInputTexture;
    unsigned int PSC0Mapping;
    unsigned int PSC1Mapping;
    unsigned int PSFinalCombinerConstants;
} D3DPIXELSHADERDEF;

// each combiner input packs a register and a mapping into one byte.
// PS_CHANNEL_ALPHA selects the alpha channel of that register
#define PS_REGISTER_ZERO 0x0
#define PS_REGISTER_C0 0x1
#define PS_REGISTER_FOG 0x3
#define PS_REGISTER_V0 0x4 // the diffuse colour
#define PS_REGISTER_V1 0x5 // the specular colour
#define PS_REGISTER_T0 0x8 // stage 0's texture. the other stages' follow
#define PS_REGISTER_R0 0xc
#define PS_REGISTER_R1 0xd
#define PS_REGISTER_V1R0_SUM 0xe
#define PS_CHANNEL_ALPHA 0x10
#define PS_INPUTMAPPING_UNSIGNED_INVERT 0x20 // 1 - x
#define PS_INPUTMAPPING_EXPAND_NORMAL 0x40 // 2x - 1
#define PS_REGISTER_ONE (PS_REGISTER_ZERO | PS_INPUTMAPPING_UNSIGNED_INVERT)
#define PS_REGISTER_NEGATIVE_ONE                                               \
    (PS_REGISTER_ZERO | PS_INPUTMAPPING_EXPAND_NORMAL)
// the four inputs of a combiner, which outputs a * b + c * d
#define PS_COMBINERINPUTS(a, b, c, d) ((a) << 24 | (b) << 16 | (c) << 8 | (d))

typedef enum D3DRESOURCETYPE {
    D3DRTYPE_NONE,
    D3DRTYPE_SURFACE,
    D3DRTYPE_VOLUME,
    D3DRTYPE_TEXTURE,
    D3DRTYPE_VOLUMETEXTURE,
    D3DRTYPE_CUBETEXTURE,
    D3DRTYPE_VERTEXBUFFER,
    D3DRTYPE_INDEXBUFFER,
    D3DRTYPE_PUSHBUFFER,
    D3DRTYPE_PALETTE,
    D3DRTYPE_FIXUP
} D3DRESOURCETYPE;

// D3DFMT_LIN_ formats, D3DFMT_YUY2 and D3DFMT_UYVY are stored in rows, and DXT
// formats in blocks of 4 by 4 pixels. the rest are swizzled
typedef enum D3DFORMAT {
    D3DFMT_L8 = 0x00,
    D3DFMT_AL8 = 0x01,
    D3DFMT_A1R5G5B5 = 0x02,
    D3DFMT_X1R5G5B5 = 0x03,
    D3DFMT_A4R4G4B4 = 0x04,
    D3DFMT_R5G6B5 = 0x05,
    D3DFMT_A8R8G8B8 = 0x06,
    D3DFMT_X8R8G8B8 = 0x07,
    D3DFMT_P8 = 0x0b,
    D3DFMT_DXT1 = 0x0c,
    D3DFMT_DXT3 = 0x0e,
    D3DFMT_DXT5 = 0x0f,
    D3DFMT_LIN_A1R5G5B5 = 0x10,
    D3DFMT_LIN_R5G6B5 = 0x11,
    D3DFMT_LIN_A8R8G8B8 = 0x12,
    D3DFMT_LIN_L8 = 0x13,
    D3DFMT_LIN_R8B8 = 0x16,
    D3DFMT_LIN_G8B8 = 0x17,
    D3DFMT_A8 = 0x19,
    D3DFMT_A8L8 = 0x1a,
    D3DFMT_LIN_AL8 = 0x1b,
    D3DFMT_LIN_X1R5G5B5 = 0x1c,
    D3DFMT_LIN_A4R4G4B4 = 0x1d,
    D3DFMT_LIN_X8R8G8B8 = 0x1e,
    D3DFMT_LIN_A8 = 0x1f,
    D3DFMT_LIN_A8L8 = 0x20,
    D3DFMT_YUY2 = 0x24,
    D3DFMT_UYVY = 0x25,
    D3DFMT_R6G5B5 = 0x27,
    D3DFMT_G8B8 = 0x28,
    D3DFMT_V8U8 = D3DFMT_G8B8,
    D3DFMT_R8B8 = 0x29,
    D3DFMT_D24S8 = 0x2a,
    D3DFMT_F24S8 = 0x2b,
    D3DFMT_D16 = 0x2c,
    D3DFMT_F16 = 0x2d,
    D3DFMT_LIN_D24S8 = 0x2e,
    D3DFMT_LIN_F24S8 = 0x2f,
    D3DFMT_LIN_D16 = 0x30,
    D3DFMT_LIN_F16 = 0x31,
    D3DFMT_L16 = 0x32,
    D3DFMT_V16U16 = 0x33,
    D3DFMT_LIN_L16 = 0x35,
    D3DFMT_LIN_R6G5B5 = 0x37,
    D3DFMT_R5G5B5A1 = 0x38,
    D3DFMT_R4G4B4A4 = 0x39,
    D3DFMT_A8B8G8R8 = 0x3a,
    D3DFMT_B8G8R8A8 = 0x3b,
    D3DFMT_R8G8B8A8 = 0x3c,
    D3DFMT_LIN_R5G5B5A1 = 0x3d,
    D3DFMT_LIN_R4G4B4A4 = 0x3e,
    D3DFMT_LIN_A8B8G8R8 = 0x3f,
    D3DFMT_LIN_B8G8R8A8 = 0x40,
    D3DFMT_LIN_R8G8B8A8 = 0x41
} D3DFORMAT;

typedef enum D3DPRIMITIVETYPE {
    D3DPT_POINTLIST = 1,
    D3DPT_LINELIST = 2,
    D3DPT_LINELOOP = 3,
    D3DPT_LINESTRIP = 4,
    D3DPT_TRIANGLELIST = 5,
    D3DPT_TRIANGLESTRIP = 6,
    D3DPT_TRIANGLEFAN = 7,
    D3DPT_QUADLIST = 8,
    D3DPT_QUADSTRIP = 9,
    D3DPT_POLYGON = 10
} D3DPRIMITIVETYPE;

// what D3DDevice_Clear clears
#define D3DCLEAR_TARGET 0xf0
#define D3DCLEAR_ZBUFFER 0x1
#define D3DCLEAR_STENCIL 0x2

// D3DDevice_SetVertexShader accepts a flexible vertex format as a handle. each
// texture coordinate set has two values or three with D3DFVF_TEXCOORDSIZE3
#define D3DFVF_XYZ 0x2
#define D3DFVF_XYZRHW 0x4
#define D3DFVF_XYZB1 0x6
#define D3DFVF_XYZB2 0x8
#define D3DFVF_XYZB3 0xa
#define D3DFVF_XYZB4 0xc
#define D3DFVF_POSITION_MASK 0xe
#define D3DFVF_NORMAL 0x10
#define D3DFVF_DIFFUSE 0x40
#define D3DFVF_SPECULAR 0x80
#define D3DFVF_TEX1 0x100
#define D3DFVF_TEX2 0x200
#define D3DFVF_TEX3 0x300
#define D3DFVF_TEX4 0x400
#define D3DFVF_TEXCOUNT_MASK 0xf00
#define D3DFVF_TEXCOUNT_SHIFT 8
#define D3DFVF_TEXTUREFORMAT3 1
#define D3DFVF_TEXCOORDSIZE3(index)                                            \
    (D3DFVF_TEXTUREFORMAT3 << ((index) * 2 + 16))

// types of a vertex declaration's inputs. VERTEX_FORMAT_FLOATS, in
// d3d8/vertex_shader.h, makes those of one to four floats
#define D3DVSDT_NONE 0x02 // no input
#define D3DVSDT_NORMPACKED3 0x16 // three values in one word
#define D3DVSDT_D3DCOLOR 0x40
#define D3DVSDT_FLOAT2H 0x72 // three floats: x, y and w

// states below D3DRS_SIMPLE_MAX go to the GPU immediately. states from there up
// to D3DRS_DEFERRED_MAX wait for the next draw. the remaining states have
// individual setters. a name ending in 0 starts a sequence that may include
// unnamed states
typedef enum D3DRENDERSTATETYPE {
    D3DRS_PSALPHAINPUTS0 = 0,
    D3DRS_PSALPHAINPUTS1,
    D3DRS_PSFINALCOMBINERINPUTSABCD = 8,
    D3DRS_PSFINALCOMBINERINPUTSEFG,
    D3DRS_PSCONSTANT0_0,
    D3DRS_PSCONSTANT0_1,
    D3DRS_PSCONSTANT1_0 = 18,
    D3DRS_PSCONSTANT1_1,
    D3DRS_PSALPHAOUTPUTS0 = 26,
    D3DRS_PSRGBINPUTS0 = 34,
    D3DRS_PSRGBINPUTS1,
    D3DRS_PSCOMPAREMODE = 42,
    D3DRS_PSFINALCOMBINERCONSTANT0,
    D3DRS_PSFINALCOMBINERCONSTANT1,
    D3DRS_PSRGBOUTPUTS0,
    D3DRS_PSCOMBINERCOUNT = 53,
    D3DRS_PS_RESERVED,
    D3DRS_PSDOTMAPPING,
    D3DRS_PSINPUTTEXTURE,
    D3DRS_ZFUNC,
    D3DRS_ALPHAFUNC,
    D3DRS_ALPHABLENDENABLE,
    D3DRS_ALPHATESTENABLE,
    D3DRS_ALPHAREF,
    D3DRS_SRCBLEND,
    D3DRS_DESTBLEND,
    D3DRS_ZWRITEENABLE,
    D3DRS_DITHERENABLE,
    D3DRS_SHADEMODE,
    D3DRS_COLORWRITEENABLE,
    D3DRS_STENCILZFAIL,
    D3DRS_STENCILPASS,
    D3DRS_STENCILFUNC,
    D3DRS_STENCILREF,
    D3DRS_STENCILMASK,
    D3DRS_STENCILWRITEMASK,
    D3DRS_BLENDOP,
    D3DRS_BLENDCOLOR,
    D3DRS_SWATHWIDTH,
    D3DRS_POLYGONOFFSETZSLOPESCALE,
    D3DRS_POLYGONOFFSETZOFFSET,
    D3DRS_POINTOFFSETENABLE,
    D3DRS_WIREFRAMEOFFSETENABLE,
    D3DRS_SOLIDOFFSETENABLE,
    D3DRS_DEPTHCLIPCONTROL,
    D3DRS_SIMPLE_MAX = 92,
    D3DRS_FOGENABLE = 92,
    D3DRS_FOGTABLEMODE,
    D3DRS_FOGSTART,
    D3DRS_FOGEND,
    D3DRS_FOGDENSITY,
    D3DRS_RANGEFOGENABLE,
    D3DRS_WRAP0,
    D3DRS_LIGHTING = 102,
    D3DRS_SPECULARENABLE,
    D3DRS_LOCALVIEWER,
    D3DRS_COLORVERTEX,
    D3DRS_BACKSPECULARMATERIALSOURCE,
    D3DRS_BACKDIFFUSEMATERIALSOURCE,
    D3DRS_BACKAMBIENTMATERIALSOURCE,
    D3DRS_BACKEMISSIVEMATERIALSOURCE,
    D3DRS_SPECULARMATERIALSOURCE,
    D3DRS_DIFFUSEMATERIALSOURCE,
    D3DRS_AMBIENTMATERIALSOURCE,
    D3DRS_EMISSIVEMATERIALSOURCE,
    D3DRS_BACKAMBIENT,
    D3DRS_AMBIENT,
    D3DRS_POINTSIZE,
    D3DRS_POINTSIZE_MIN,
    D3DRS_POINTSPRITEENABLE,
    D3DRS_POINTSCALEENABLE,
    D3DRS_POINTSCALE_A,
    D3DRS_POINTSCALE_B,
    D3DRS_POINTSCALE_C,
    D3DRS_POINTSIZE_MAX,
    D3DRS_PATCHEDGESTYLE,
    D3DRS_PATCHSEGMENTS,
    D3DRS_SWAPFILTER,
    D3DRS_PRESENTATIONINTERVAL,
    D3DRS_DEFERRED_MAX = 136,
    D3DRS_PSTEXTUREMODES = 136,
    D3DRS_VERTEXBLEND,
    D3DRS_FOGCOLOR,
    D3DRS_FILLMODE,
    D3DRS_BACKFILLMODE,
    D3DRS_TWOSIDEDLIGHTING,
    D3DRS_NORMALIZENORMALS,
    D3DRS_ZENABLE,
    D3DRS_STENCILENABLE,
    D3DRS_STENCILFAIL,
    D3DRS_FRONTFACE,
    D3DRS_CULLMODE,
    D3DRS_TEXTUREFACTOR,
    D3DRS_ZBIAS,
    D3DRS_LOGICOP,
    D3DRS_EDGEANTIALIAS,
    D3DRS_MULTISAMPLEANTIALIAS,
    D3DRS_MULTISAMPLEMASK,
    D3DRS_MULTISAMPLEMODE,
    D3DRS_MULTISAMPLERENDERTARGETMODE,
    D3DRS_SHADOWFUNC,
    D3DRS_LINEWIDTH,
    D3DRS_SAMPLEALPHA,
    D3DRS_DXT1NOISEENABLE,
    D3DRS_YUVENABLE,
    D3DRS_OCCLUSIONCULLENABLE,
    D3DRS_STENCILCULLENABLE,
    D3DRS_ROPZCMPALWAYSREAD,
    D3DRS_ROPZREAD,
    D3DRS_DONOTCULLUNCOMPRESSED,
    D3DRS_MAX
} D3DRENDERSTATETYPE;

// for D3DRS_SRCBLEND and D3DRS_DESTBLEND
typedef enum D3DBLEND {
    D3DBLEND_ZERO = 0,
    D3DBLEND_ONE = 1,
    D3DBLEND_SRCCOLOR = 0x300,
    D3DBLEND_INVSRCCOLOR = 0x301,
    D3DBLEND_SRCALPHA = 0x302,
    D3DBLEND_INVSRCALPHA = 0x303,
    D3DBLEND_INVDESTCOLOR = 0x307,
    D3DBLEND_CONSTANTCOLOR = 0x8001,
    D3DBLEND_CONSTANTALPHA = 0x8003,
    D3DBLEND_INVCONSTANTALPHA = 0x8004
} D3DBLEND;

// for D3DRS_BLENDOP
typedef enum D3DBLENDOP {
    D3DBLENDOP_ADD = 0x8006,
    D3DBLENDOP_REVSUBTRACT = 0x800b
} D3DBLENDOP;

// for D3DRS_ZFUNC, D3DRS_ALPHAFUNC, D3DRS_STENCILFUNC and D3DRS_SHADOWFUNC
typedef enum D3DCMPFUNC {
    D3DCMP_NEVER = 0x200,
    D3DCMP_EQUAL = 0x202,
    D3DCMP_LESSEQUAL = 0x203,
    D3DCMP_GREATER = 0x204,
    D3DCMP_NOTEQUAL = 0x205,
    D3DCMP_GREATEREQUAL = 0x206,
    D3DCMP_ALWAYS = 0x207
} D3DCMPFUNC;

// for D3DRS_STENCILFAIL, D3DRS_STENCILZFAIL and D3DRS_STENCILPASS
typedef enum D3DSTENCILOP {
    D3DSTENCILOP_ZERO = 0,
    D3DSTENCILOP_KEEP = 0x1e00,
    D3DSTENCILOP_REPLACE = 0x1e01,
    D3DSTENCILOP_INVERT = 0x150a
} D3DSTENCILOP;

// for D3DRS_FILLMODE
typedef enum D3DFILLMODE {
    D3DFILL_WIREFRAME = 0x1b01,
    D3DFILL_SOLID = 0x1b02
} D3DFILLMODE;

// for D3DRS_CULLMODE
typedef enum D3DCULL { D3DCULL_NONE = 0, D3DCULL_CW = 0x900 } D3DCULL;

// for D3DRS_ZENABLE. D3DZB_USEW takes the depth from w
typedef enum D3DZBUFFERTYPE {
    D3DZB_FALSE = 0,
    D3DZB_TRUE = 1,
    D3DZB_USEW = 2
} D3DZBUFFERTYPE;

#define D3DVBF_DISABLE 0 // for D3DRS_VERTEXBLEND
#define D3DLOGICOP_NONE 0 // for D3DRS_LOGICOP
#define D3DCOLORWRITEENABLE_ALL 0x01010101 // for D3DRS_COLORWRITEENABLE

// the states of a texture stage. those below D3DTSS_BUMPENVMAT00 go to the chip
// with the next draw, and each of the rest has a setter of its own
typedef enum D3DTEXTURESTAGESTATETYPE {
    D3DTSS_ADDRESSU,
    D3DTSS_ADDRESSV,
    D3DTSS_ADDRESSW,
    D3DTSS_MAGFILTER,
    D3DTSS_MINFILTER,
    D3DTSS_MIPFILTER,
    D3DTSS_MIPMAPLODBIAS,
    D3DTSS_MAXMIPLEVEL,
    D3DTSS_MAXANISOTROPY,
    D3DTSS_COLORKEYOP,
    D3DTSS_COLORSIGN,
    D3DTSS_ALPHAKILL,
    D3DTSS_COLOROP,
    D3DTSS_COLORARG0,
    D3DTSS_COLORARG1,
    D3DTSS_COLORARG2,
    D3DTSS_ALPHAOP,
    D3DTSS_ALPHAARG0,
    D3DTSS_ALPHAARG1,
    D3DTSS_ALPHAARG2,
    D3DTSS_RESULTARG,
    D3DTSS_TEXTURETRANSFORMFLAGS,
    D3DTSS_BUMPENVMAT00,
    D3DTSS_BUMPENVMAT01,
    D3DTSS_BUMPENVMAT11,
    D3DTSS_BUMPENVMAT10,
    D3DTSS_BUMPENVLSCALE,
    D3DTSS_BUMPENVLOFFSET = 27,
    D3DTSS_TEXCOORDINDEX,
    D3DTSS_BORDERCOLOR,
    D3DTSS_COLORKEYCOLOR,
    D3DTSS_MAX = 32
} D3DTEXTURESTAGESTATETYPE;

#define D3DTSS_MAXSTAGES 4

// for D3DTSS_COLOROP and D3DTSS_ALPHAOP. D3DTOP_DISABLE ends the stages. on
// stage 0 it passes the diffuse colour through
typedef enum D3DTEXTUREOP {
    D3DTOP_DISABLE = 1,
    D3DTOP_SELECTARG1,
    D3DTOP_SELECTARG2,
    D3DTOP_MODULATE,
    D3DTOP_MODULATE2X,
    D3DTOP_MODULATE4X,
    D3DTOP_ADD,
    D3DTOP_ADDSIGNED,
    D3DTOP_ADDSIGNED2X,
    D3DTOP_SUBTRACT,
    D3DTOP_ADDSMOOTH,
    D3DTOP_BLENDDIFFUSEALPHA,
    D3DTOP_BLENDCURRENTALPHA,
    D3DTOP_BLENDTEXTUREALPHA,
    D3DTOP_BLENDFACTORALPHA,
    D3DTOP_BLENDTEXTUREALPHAPM,
    D3DTOP_PREMODULATE,
    D3DTOP_MODULATEALPHA_ADDCOLOR,
    D3DTOP_MODULATECOLOR_ADDALPHA,
    D3DTOP_MODULATEINVALPHA_ADDCOLOR,
    D3DTOP_MODULATEINVCOLOR_ADDALPHA,
    D3DTOP_DOTPRODUCT3,
    D3DTOP_MULTIPLYADD,
    D3DTOP_LERP,
    D3DTOP_BUMPENVMAP,
    D3DTOP_BUMPENVMAPLUMINANCE
} D3DTEXTUREOP;

// combine a texture stage source with optional D3DTA_COMPLEMENT and
// D3DTA_ALPHAREPLICATE bits
#define D3DTA_SELECTMASK 0x0f
#define D3DTA_DIFFUSE 0x00
#define D3DTA_CURRENT 0x01 // previous stage result, diffuse at stage 0
#define D3DTA_TEXTURE 0x02
#define D3DTA_TFACTOR 0x03
#define D3DTA_SPECULAR 0x04
#define D3DTA_TEMP 0x05
#define D3DTA_COMPLEMENT 0x10 // 1 less the source
#define D3DTA_ALPHAREPLICATE 0x20 // the source's alpha, in every channel

// for D3DTSS_ADDRESSU, D3DTSS_ADDRESSV and D3DTSS_ADDRESSW
typedef enum D3DTEXTUREADDRESS {
    D3DTADDRESS_WRAP = 1,
    D3DTADDRESS_MIRROR = 2,
    D3DTADDRESS_CLAMP = 3,
    D3DTADDRESS_BORDER = 4
} D3DTEXTUREADDRESS;

// for D3DTSS_MAGFILTER, D3DTSS_MINFILTER, D3DTSS_MIPFILTER and
// D3DRS_SWAPFILTER
typedef enum D3DTEXTUREFILTERTYPE {
    D3DTEXF_NONE = 0,
    D3DTEXF_POINT = 1,
    D3DTEXF_LINEAR = 2,
    D3DTEXF_ANISOTROPIC = 3,
    D3DTEXF_QUINCUNX = 4,
    D3DTEXF_GAUSSIANCUBIC = 5
} D3DTEXTUREFILTERTYPE;

// for D3DTSS_TEXTURETRANSFORMFLAGS: the coordinates a texture's matrix gives
typedef enum D3DTEXTURETRANSFORMFLAGS {
    D3DTTFF_DISABLE = 0,
    D3DTTFF_COUNT2 = 2,
    D3DTTFF_COUNT3 = 3,
    D3DTTFF_PROJECTED = 256 // divide by the last coordinate
} D3DTEXTURETRANSFORMFLAGS;

// coordinates for D3DTSS_TEXCOORDINDEX to make, or'ed with a set's index
#define D3DTSS_TCI_CAMERASPACENORMAL 0x10000
#define D3DTSS_TCI_CAMERASPACEPOSITION 0x20000
#define D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR 0x30000
#define D3DTSS_TCI_OBJECT 0x40000

#define D3DTALPHAKILL_ENABLE 4 // for D3DTSS_ALPHAKILL

// for D3DTSS_COLORSIGN
#define D3DTSIGN_RSIGNED 0x20000000
#define D3DTSIGN_GSIGNED 0x40000000
#define D3DTSIGN_BSIGNED 0x80000000

typedef enum D3DTRANSFORMSTATETYPE {
    D3DTS_VIEW,
    D3DTS_PROJECTION,
    D3DTS_TEXTURE0,
    D3DTS_TEXTURE1,
    D3DTS_WORLD = 6,
    D3DTS_WORLD1,
    D3DTS_WORLD2,
    D3DTS_MAX = 10
} D3DTRANSFORMSTATETYPE;

// for D3DRS_FOGTABLEMODE
typedef enum D3DFOGMODE {
    D3DFOG_NONE,
    D3DFOG_EXP,
    D3DFOG_EXP2,
    D3DFOG_LINEAR
} D3DFOGMODE;

#endif
