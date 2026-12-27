#include "source_frame.h"
#include "content/texture.h"
#include "kept_inputs.h"
#include "model_draws.h"
#include "vertex_data.h"
#include "vertex_light.h"
#include "vertex_program.h"
#include <d3d8.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/math.h"
#include "d3d8/resource.h"
#include "movie/player.h"
#include "system/disc_error.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mirror.h"
#include "graphics_memory.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "file/block.h"
#include "math/float.h"
#include "render/shader.h"
#include "render/xpr.h"
#include "screen/buffer.h"
#include "shadow/buffer.h"
#include "stage/dock.h"
#include "ui/image_bank.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <numeric>
#include <stdexcept>
#include <string>

extern Dock docks[DOCKS];

// The offsets and scales that the SDK gives the chip for a vertex program.
extern void viewport_offset_and_scale(float *offset, float *scale);
extern PixelShader *screen_filter_taps_shader, *screen_filter_shade_shader;
extern PixelShader *bump_pixel_shader;
extern int draw_queue_buckets[DRAW_GROUPS];
extern Mirror mirrors[MIRRORS];
extern MirrorTarget mirror_targets[MIRROR_TARGETS];

namespace ngb
{
Unsupported::Unsupported(const char *state, unsigned value)
    : std::runtime_error(std::string("Invalid or unsupported draw ") + state +
                         " " + std::to_string(value)),
      value(value), state(state)
{
}

void unsupported(const char *state, unsigned value)
{
    throw Unsupported(state, value);
}

namespace
{
using namespace frame;

// The source stores row vectors and multiplies on the left. Metal reads
// the same bytes as columns and multiplies on the right.
frame::Matrix matrix(const D3DMATRIX &m)
{
    return std::bit_cast<frame::Matrix>(m);
}

frame::Matrix product(const D3DMATRIX &a, const D3DMATRIX &b)
{
    frame::Matrix result{};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            for (int k = 0; k < 4; ++k) {
                result[4 * i + j] += a.m[i][k] * b.m[k][j];
            }
        }
    }
    return result;
}

// A loaded bank's file. Play and the menus take turns in one buffer, and
// shared_files_release drops its file blocks at each turn. The item slots keep
// their banks there, and the game draws from them again. Such a bank has only
// its own header to give its size.
std::span<const std::byte> bank_file(const ImageBank &bank)
{
    const auto *bytes = reinterpret_cast<const std::byte *>(bank.file);
    const auto start = FileAddress(bank.file);
    const auto end = start + bank.file->dwTotalSize;
    for (const auto &block : file_blocks) {
        if (!block.used || block.start >= end || block.end <= start) {
            continue;
        }
        if (block.start != start) {
            throw std::runtime_error("another file over a loaded image bank");
        }
        return {bytes, block.end - start};
    }
    return {bytes, end - start};
}

// The resource of a registered bank whose header lies here.
std::optional<content::XprResource> resource_at(std::span<const std::byte> file,
                                                uintptr_t address)
{
    const content::XprView view(file, content::XprLayout::registered_bank);
    for (const auto &item : view.resources) {
        if (uintptr_t(item.header.bytes().data()) == address) {
            return item;
        }
    }
    return std::nullopt;
}

std::optional<content::XprResource> bank_resource(D3DResource *resource)
{
    const auto address = uintptr_t(resource);
    for (const auto &bank : image_banks) {
        if (!bank.loaded || address < uintptr_t(bank.file) ||
            address >= uintptr_t(bank.data)) {
            continue;
        }
        const auto found = resource_at(bank_file(bank), address);
        if (!found) {
            throw std::runtime_error("image reference between bank headers");
        }
        return found;
    }
    // shared_files_release lets go of the menus' banks in the turn that closes
    // them, with their last quads still in the draw list. The chip finds the
    // images where they were, because the files go later.
    for (const auto &block : file_blocks) {
        if (!block.used || address < block.start || address >= block.end) {
            continue;
        }
        const std::span file(reinterpret_cast<const std::byte *>(block.start),
                             block.end - block.start);
        unsigned magic = 0;
        if (file.size() > sizeof magic) {
            std::memcpy(&magic, file.data(), sizeof magic);
        }
        if (magic == XPR_MAGIC_REGISTERED) {
            return resource_at(file, address);
        }
    }
    // The notice of a bad disc has an image of its own. The second word of its
    // header is its size.
    if (const auto *base = static_cast<const std::byte *>(disc_error_memory);
        base && resource == disc_error_texture) {
        unsigned bytes = 0;
        std::memcpy(&bytes, base + 4, sizeof(bytes));
        return content::XprView({base, bytes},
                                content::XprLayout::registered_bank)
            .resources.front();
    }
    return std::nullopt;
}

// How far the SDK moves screen positions, in pixels. D3D puts the center of a
// pixel on whole coordinates. The chip, like Metal, puts an edge there, so the
// default is half a pixel and the 1/32 that chip_position needs.
std::array<float, 2> screen_offset()
{
    auto &device = *D3D__pDevice;
    if (half_pixel_is_on(&device)) {
        unsupported("multisampled target", device.flags);
    }
    return {device.offset_x, device.offset_y};
}

// The chip cuts a screen position to four bits of fraction, toward zero. The
// SDK's extra 1/32 makes that round to the nearest on the screen. Metal keeps
// more bits.
float chip_position(float moved)
{
    return std::trunc(moved * 16) / 16;
}

Color color(unsigned argb)
{
    return {((argb >> 16) & 255) / 255.F, ((argb >> 8) & 255) / 255.F,
            (argb & 255) / 255.F, (argb >> 24) / 255.F};
}

struct Attribute {
    unsigned offset, format;

    Attribute(unsigned which, unsigned format, unsigned bytes, unsigned stride,
              bool required = false)
    {
        const auto &a = fvf_vertex_shader.inputs[which];
        offset = a.offset;
        this->format = a.format;
        if (!required && a.format == D3DVSDT_NONE) {
            return;
        }
        if (a.format != format || a.stream || offset > stride ||
            bytes > stride - offset) {
            unsupported("vertex input", which);
        }
    }

    explicit operator bool() const
    {
        return format != D3DVSDT_NONE;
    }

    template <class T> T load(const unsigned char *data) const
    {
        T result;
        std::memcpy(&result, data + offset, sizeof result);
        return result;
    }
};

using Pair = std::array<float, 2>;

Vec transform(Vec v, const D3DMATRIX &m, float w)
{
    Vec r;
    for (int i = 0; i < 3; ++i) {
        r[i] = v[0] * m.m[0][i] + v[1] * m.m[1][i] + v[2] * m.m[2][i] +
               w * m.m[3][i];
    }
    return r;
}

// D3DTSS_TEXCOORDINDEX names a set of the vertex in its low half, or in its
// high half a way to make coordinates from the camera's view.
constexpr unsigned texcoord_set = 0xffff, texcoord_generation = ~texcoord_set;

// Where a texture stage finds its coordinates, and the matrix by which the game
// moves them.
class Coordinates
{
  public:
    Coordinates(unsigned stage, unsigned stride)
        : source_(D3D__TextureState[stage][D3DTSS_TEXCOORDINDEX] &
                  texcoord_generation)
    {
        const auto *states = D3D__TextureState[stage];
        if (!source_) {
            const auto set = states[D3DTSS_TEXCOORDINDEX] & texcoord_set;
            if (set >= D3DTSS_MAXSTAGES) {
                unsupported("set of texture coordinates", set);
            }
            set_.emplace(VERTEX_INPUT_TEXCOORD0 + set, VERTEX_FORMAT_FLOATS(2),
                         8, stride);
            if (!*set_) {
                kept_ = kept_coordinates(stage);
            }
        } else if (source_ != D3DTSS_TCI_CAMERASPACEPOSITION &&
                   !reads_normals()) {
            unsupported("generated texture coordinates", source_);
        }
        const auto flags = states[D3DTSS_TEXTURETRANSFORMFLAGS];
        // The third of the generated coordinates has no place in a flat image.
        if (!stage && source_ == D3DTSS_TCI_CAMERASPACEPOSITION &&
            flags == (D3DTTFF_COUNT3 | D3DTTFF_PROJECTED)) {
            projected_ = true;
        } else if (flags == D3DTTFF_COUNT2 ||
                   (source_ && flags == D3DTTFF_COUNT3)) {
            matrix_ = &D3D__pDevice->transforms[D3DTS_TEXTURE0 + stage];
        } else if (flags != D3DTTFF_DISABLE) {
            unsupported("texture transform", flags);
        }
    }

    bool reads_normals() const
    {
        return source_ == D3DTSS_TCI_CAMERASPACENORMAL ||
               source_ == D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR;
    }

    // From a place in the world to coordinates over the number that the chip
    // divides them by at each pixel. The SDK takes the third one for it.
    std::optional<frame::Matrix> projector() const
    {
        if (!projected_) {
            return {};
        }
        const auto &t = D3D__pDevice->transforms;
        auto moved = t[D3DTS_TEXTURE0];
        for (auto &row : moved.m) {
            row[3] = std::exchange(row[2], 0);
        }
        return product(t[D3DTS_VIEW], moved);
    }

    // The place and the normal are the vertex's in the camera's space.
    Pair load(const unsigned char *data, const Vec &eye,
              const Vec &normal) const
    {
        // sdk/d3d8/send/states.cpp takes a pair to have a third coordinate of
        // 1 and no fourth, so the third row moves it. Generated coordinates
        // have all three, and the fourth row moves them.
        Vec at;
        if (set_) {
            const auto [u, v] = *set_ ? set_->load<Pair>(data) : kept_;
            at = {u, v, 1};
        } else if (source_ == D3DTSS_TCI_CAMERASPACENORMAL) {
            at = normal;
        } else {
            at = reads_normals() ? reflection(eye, normal) : eye;
        }
        if (!matrix_) {
            return {at[0], at[1]};
        }
        const auto moved = transform(at, *matrix_, set_ ? 0 : 1);
        return {moved[0], moved[1]};
    }

  private:
    unsigned source_; // a D3DTSS_TCI_ value, or 0 for a set
    std::optional<Attribute> set_;
    Pair kept_{}; // for vertices without that set
    const D3DMATRIX *matrix_ = nullptr;
    bool projected_ = false;
};

// The renderer keeps the coordinates of its four stages in three fields.
void place(frame::Vertex &v, unsigned stage, Pair at)
{
    switch (stage) {
    case 0:
        v.u = at[0];
        v.v = at[1];
        break;
    case 1:
        v.mask_u = at[0];
        v.mask_v = at[1];
        break;
    default:
        v.extra_uv[2 * stage - 4] = at[0];
        v.extra_uv[2 * stage - 3] = at[1];
    }
}

// The weights of a model's vertices. A model of two bones brings the first
// one's share, and a model of three the first two. The last takes the rest.
class Weights
{
  public:
    explicit Weights(unsigned stride)
        : count_(fvf_vertex_shader.inputs[VERTEX_INPUT_WEIGHTS].format ==
                         VERTEX_FORMAT_FLOATS(2)
                     ? 2
                     : 1),
          input_(VERTEX_INPUT_WEIGHTS, VERTEX_FORMAT_FLOATS(count_),
                 count_ * sizeof(float), stride)
    {
        if (!input_) {
            count_ = 0;
        }
    }
    unsigned bones() const
    {
        return count_ + 1;
    }
    Shares load(const unsigned char *data) const
    {
        Shares shares{};
        float rest = 1;
        for (unsigned i = 0; i < count_; ++i) {
            shares[i] = input_.load<float>(data + i * sizeof(float));
            rest -= shares[i];
        }
        shares[count_] = rest;
        return shares;
    }

  private:
    unsigned count_;
    Attribute input_;
};

Vec skin(Vec v, float w, const Shares &shares, unsigned bones,
         const D3DMATRIX *world)
{
    Vec to{};
    for (unsigned bone = 0; bone < bones; ++bone) {
        const auto part = transform(v, world[bone], w);
        for (unsigned i = 0; i < to.size(); ++i) {
            to[i] += part[i] * shares[bone];
        }
    }
    return to;
}

Combine operation(const unsigned *s, unsigned op, bool first_stage = false)
{
    auto first = s[op + 2], second = s[op + 3];
    switch (s[op]) {
    case D3DTOP_SELECTARG2:
        first = second;
        [[fallthrough]];
    case D3DTOP_SELECTARG1:
        switch (first) {
        case D3DTA_CURRENT:
            return Combine::current;
        case D3DTA_TEXTURE:
            return Combine::texture;
        case D3DTA_DIFFUSE:
            return Combine::diffuse;
        case D3DTA_TFACTOR:
            return Combine::factor;
        }
        break;
    case D3DTOP_MODULATE:
        if (second == D3DTA_CURRENT ||
            (first_stage && second == D3DTA_DIFFUSE)) {
            switch (first) {
            case D3DTA_TEXTURE:
                return Combine::modulate;
            case D3DTA_DIFFUSE:
                return Combine::modulate_diffuse;
            case D3DTA_TFACTOR:
                return Combine::modulate_factor;
            }
        }
        if (first == D3DTA_CURRENT && second == D3DTA_TEXTURE) {
            return Combine::modulate;
        }
        if (first == D3DTA_TEXTURE && second == D3DTA_TFACTOR) {
            return Combine::texture_factor;
        }
        if (first == D3DTA_TEXTURE && second == D3DTA_DIFFUSE) {
            return Combine::texture_diffuse;
        }
        break;
    case D3DTOP_MODULATE2X:
        if ((first == D3DTA_CURRENT && second == D3DTA_TFACTOR) ||
            (first == D3DTA_TFACTOR && second == D3DTA_CURRENT)) {
            return Combine::modulate_factor_2x;
        }
        if ((first == D3DTA_TEXTURE && second == D3DTA_CURRENT) ||
            (first == D3DTA_CURRENT && second == D3DTA_TEXTURE)) {
            return Combine::modulate_2x;
        }
        if (first == D3DTA_TEXTURE && second == D3DTA_TFACTOR) {
            return Combine::texture_factor_2x;
        }
        break;
    case D3DTOP_MODULATE4X:
        if ((first == D3DTA_TEXTURE && second == D3DTA_CURRENT) ||
            (first == D3DTA_CURRENT && second == D3DTA_TEXTURE)) {
            return Combine::modulate_4x;
        }
        break;
    case D3DTOP_MULTIPLYADD:
        // The source combiner computes arg0 + arg1 * arg2.
        if (s[op + 1] == D3DTA_CURRENT &&
            s[D3DTSS_RESULTARG] == D3DTA_CURRENT &&
            ((first == D3DTA_TEXTURE && second == D3DTA_DIFFUSE) ||
             (first == D3DTA_DIFFUSE && second == D3DTA_TEXTURE))) {
            return Combine::multiply_add;
        }
        break;
    case D3DTOP_BLENDTEXTUREALPHA:
        if (first == D3DTA_TEXTURE && second == D3DTA_CURRENT) {
            return Combine::blend_texture_alpha;
        }
        break;
    case D3DTOP_BLENDFACTORALPHA:
        if (first == D3DTA_TEXTURE && second == D3DTA_CURRENT) {
            return Combine::blend_factor_alpha;
        }
    }
    unsupported("texture operation", s[op]);
}

Address address(const unsigned *s)
{
    if (s[D3DTSS_ADDRESSU] != s[D3DTSS_ADDRESSV]) {
        unsupported("texture address of its own for V", s[D3DTSS_ADDRESSV]);
    }
    switch (s[D3DTSS_ADDRESSU]) {
    case D3DTADDRESS_WRAP:
        return Address::repeat;
    case D3DTADDRESS_CLAMP:
        return Address::clamp;
    case D3DTADDRESS_MIRROR:
        return Address::mirror;
    }
    unsupported("texture address", s[D3DTSS_ADDRESSU]);
}

// The bias that sdk/d3d8/send/states.cpp gives the chip, which has no more than
// 16 levels in steps of 1/256. reflector_bump_states_set leaves one that is no
// number, and that comes out as the least.
float level_bias(const unsigned *s)
{
    constexpr float steps = 256;
    const int bias =
        float_truncate(bits_float(s[D3DTSS_MIPMAPLODBIAS]) * steps + 0.5F);
    return std::clamp(bias, -0x1000, 0xfff) / steps;
}

// How a stage reads its image, by the state of one of the chip's.
void sample(State &state, unsigned stage, unsigned from)
{
    const auto *s = D3D__TextureState[from];
    const auto filter = s[D3DTSS_MINFILTER];
    if ((filter != D3DTEXF_LINEAR && filter != D3DTEXF_POINT) ||
        s[D3DTSS_MAGFILTER] != filter) {
        unsupported("texture filter", s[D3DTSS_MAGFILTER]);
    }
    state.filter = Filter::linear;
    if (filter == D3DTEXF_POINT) {
        state.stage_filter[stage] = Filter::nearest;
    }
    state.stage_address[stage] = address(s);
    auto &to = state.stages[stage];
    to.lod_bias = level_bias(s);
    switch (s[D3DTSS_MIPFILTER]) {
    case D3DTEXF_NONE:
        to.mips = MipFilter::none;
        break;
    case D3DTEXF_POINT:
        to.mips = MipFilter::nearest;
        break;
    case D3DTEXF_LINEAR:
        to.mips = MipFilter::linear;
        break;
    default:
        unsupported("filter between levels", s[D3DTSS_MIPFILTER]);
    }
}

void sample(State &state, unsigned stage)
{
    sample(state, stage, stage);
}
} // namespace

void source_stencil(State &state)
{
    const auto &r = D3D__RenderState;
    auto writes = r[D3DRS_COLORWRITEENABLE];
    if (!r[D3DRS_STENCILENABLE]) {
        if (writes != D3DCOLORWRITEENABLE_ALL) {
            unsupported("color mask", writes);
        }
        return;
    }
    auto pass = r[D3DRS_STENCILPASS];
    auto func = r[D3DRS_STENCILFUNC];
    auto mask = r[D3DRS_STENCILMASK] & 255;
    auto output = r[D3DRS_STENCILWRITEMASK] & 255;
    for (auto failed : {r[D3DRS_STENCILFAIL], r[D3DRS_STENCILZFAIL]}) {
        if (failed != D3DSTENCILOP_KEEP) {
            unsupported("stencil failure", failed);
        }
    }
    state.stencil_ref = uint8_t(r[D3DRS_STENCILREF]);
    // src/stage/piece/stencil.cpp has a pair of pieces for this bit. One sets
    // it, and the other shows only outside of the first.
    constexpr unsigned bit = 0x80;
    if (mask == bit && output == bit && state.stencil_ref == bit) {
        if (!writes && func == D3DCMP_ALWAYS && pass == D3DSTENCILOP_REPLACE) {
            state.stencil = Stencil::mark;
            return;
        }
        if (writes == D3DCOLORWRITEENABLE_ALL && func == D3DCMP_NOTEQUAL &&
            pass == D3DSTENCILOP_KEEP) {
            state.stencil = Stencil::unmarked;
            return;
        }
    }
    if (writes == D3DCOLORWRITEENABLE_ALL) {
        if (func == D3DCMP_ALWAYS && pass == D3DSTENCILOP_KEEP) {
            return;
        }
        if (func == D3DCMP_ALWAYS && pass == D3DSTENCILOP_REPLACE &&
            (output == 3 || output == 255)) {
            state.stencil =
                output == 3 ? Stencil::replace : Stencil::replace_all;
            return;
        }
        if (mask == 3 && output == 3 && func == D3DCMP_EQUAL &&
            pass == D3DSTENCILOP_ZERO) {
            state.stencil = Stencil::equal_zero;
            return;
        }
        // With a full mask, zero on a match with zero leaves all bits intact.
        if (mask == 255 && func == D3DCMP_EQUAL &&
            (pass == D3DSTENCILOP_KEEP ||
             (!state.stencil_ref && pass == D3DSTENCILOP_ZERO))) {
            state.stencil = Stencil::equal;
            return;
        }
        // mesh_stencil_draw leaves its test behind. A stage part queued
        // between stencil_masks_reset and stencil_states_keep draws with it.
        // Opaque parts mark only the low two bits, so under a reference such
        // as 0xfe that part is hidden.
        if (mask == 255 && output == 255 && func == D3DCMP_EQUAL &&
            pass == D3DSTENCILOP_ZERO) {
            state.stencil = Stencil::equal_zero_all;
            return;
        }
    } else if (!writes && mask == 3 && output == 3 &&
               func == D3DCMP_LESSEQUAL && pass == D3DSTENCILOP_INVERT) {
        state.stencil = Stencil::invert;
        return;
    }
    unsupported("stencil pass", pass);
}

namespace
{
// D3DRS_ZBIAS pulls a decal in front of the surface it lies on by both of these
// at once, as sdk/d3d8/state/z_bias.cpp shows. The passes that fill the shadow
// buffers set the two apart and push their casters back.
void depth_offset(State &state)
{
    const auto &r = D3D__RenderState;
    if (r[D3DRS_SOLIDOFFSETENABLE]) {
        state.depth_offset = {bits_float(r[D3DRS_POLYGONOFFSETZOFFSET]),
                              bits_float(r[D3DRS_POLYGONOFFSETZSLOPESCALE])};
    }
}

// sdk/d3d8/send/states.cpp turns these registers into the chip's fog. The chip
// mixes by the depth in front of the eye. The renderer reads that depth from
// the last clip coordinate, which a projection like the camera's copies.
void fog(State &state)
{
    const auto &r = D3D__RenderState;
    if (!r[D3DRS_FOGENABLE]) {
        return;
    }
    const auto mode = r[D3DRS_FOGTABLEMODE];
    // Without a mode each vertex brings its own share of fog.
    if (mode != D3DFOG_LINEAR && mode != D3DFOG_EXP && mode != D3DFOG_EXP2) {
        unsupported("fog mode", mode);
    }
    if (r[D3DRS_RANGEFOGENABLE]) {
        unsupported("range fog", mode);
    }
    const auto &lens = D3D__pDevice->transforms[D3DTS_PROJECTION];
    if (lens._14 != 0 || lens._24 != 0 || lens._34 != 1 || lens._44 != 0) {
        unsupported("projection under fog", mode);
    }
    Fog fog{color(r[D3DRS_FOGCOLOR]), int(mode), bits_float(r[D3DRS_FOGSTART]),
            bits_float(r[D3DRS_FOGEND]), bits_float(r[D3DRS_FOGDENSITY])};
    if (mode == D3DFOG_LINEAR && fog.start == fog.end) {
        // The SDK gives an empty range a slope of 8192. From a depth of 2048 on
        // that is steeper than two neighboring numbers can show.
        fog.start =
            std::fmin(fog.end - 1 / 8192.F, std::nextafter(fog.end, -INFINITY));
    }
    state.fog = fog;
}

// Which pixels a strip covers, and the depth it leaves there.
void coverage(State &state)
{
    const auto &r = D3D__RenderState;
    state.primitive = Primitive::strip;
    depth_offset(state);
    // sdk/d3d8/render_target.cpp keeps the test off without a depth buffer.
    state.depth_test =
        r[D3DRS_ZENABLE] != D3DZB_FALSE && D3D__pDevice->depth_buffer;
    // The chip writes no depth while its test is off.
    state.depth_write = state.depth_test && r[D3DRS_ZWRITEENABLE];
    switch (r[D3DRS_CULLMODE]) {
    case D3DCULL_NONE:
        break;
    case D3DCULL_CW:
        state.cull = Cull::clockwise;
        break;
    default:
        unsupported("culling", r[D3DRS_CULLMODE]);
    }
}

// Without a color to write, only what takes whole pixels out of a strip still
// matters. The passes that fill shadow buffers use none of it.
void depth_alone()
{
    const auto &r = D3D__RenderState;
    if (r[D3DRS_ALPHATESTENABLE]) {
        unsupported("alpha test in a depth pass", r[D3DRS_ALPHAFUNC]);
    }
    if (r[D3DRS_STENCILENABLE]) {
        unsupported("stencil in a depth pass", r[D3DRS_STENCILFUNC]);
    }
    for (unsigned i = 0; i < D3DTSS_MAXSTAGES; ++i) {
        const auto &s = D3D__TextureState[i];
        if (D3D__pDevice->textures[i] &&
            (s[D3DTSS_ALPHAKILL] || s[D3DTSS_COLORKEYOP])) {
            unsupported("texture that cuts a depth pass", i);
        }
    }
}

// Which pixels the alpha of the draw takes out of what a strip covers.
void cut_out(State &state)
{
    const auto &r = D3D__RenderState;
    state.alpha_test = r[D3DRS_ALPHATESTENABLE];
    if (state.alpha_test) {
        state.alpha_ref = r[D3DRS_ALPHAREF];
        if (r[D3DRS_ALPHAFUNC] == D3DCMP_GREATEREQUAL) {
            // At least 8 is more than 7, and every alpha is at least 0.
            state.alpha_test = state.alpha_ref;
            state.alpha_ref -= state.alpha_test;
        } else if (r[D3DRS_ALPHAFUNC] == D3DCMP_ALWAYS) {
            // mirror_plane_stencil_draw leaves this for the effects after it.
            state.alpha_test = false;
        } else if (r[D3DRS_ALPHAFUNC] != D3DCMP_GREATER) {
            unsupported("alpha test", r[D3DRS_ALPHAFUNC]);
        }
    }
}

// What happens to the color of a pixel that the strip covers.
void output(State &state)
{
    source_stencil(state);
    cut_out(state);
    source_blend(state);
}

void raster(State &state)
{
    coverage(state);
    output(state);
    fog(state);
    state.factor = color(D3D__RenderState[D3DRS_TEXTUREFACTOR]);
}
} // namespace

void source_blend(frame::State &state)
{
    const auto &r = D3D__RenderState;
    if (!r[D3DRS_ALPHABLENDENABLE]) {
        state.blend = Blend::opaque;
        return;
    }
    switch (r[D3DRS_BLENDOP]) {
    case D3DBLENDOP_ADD:
        state.blend_operation = BlendOperation::add;
        break;
    case D3DBLENDOP_REVSUBTRACT:
        state.blend_operation = BlendOperation::reverse_subtract;
        break;
    default:
        unsupported("blend operation", r[D3DRS_BLENDOP]);
    }
    const auto src = r[D3DRS_SRCBLEND], dst = r[D3DRS_DESTBLEND];
    if (dst == D3DBLEND_ONE) {
        if (src == D3DBLEND_ONE) {
            state.blend = Blend::one_add;
        } else if (src == D3DBLEND_SRCALPHA) {
            state.blend = Blend::add;
        } else if (src == D3DBLEND_CONSTANTCOLOR) {
            state.blend_color = color(r[D3DRS_BLENDCOLOR]);
            state.blend = Blend::constant_add;
        } else {
            unsupported("additive source blend", src);
        }
    } else if (dst == D3DBLEND_INVSRCALPHA) {
        if (src == D3DBLEND_ONE) {
            state.blend = Blend::premultiplied;
        } else if (src == D3DBLEND_SRCALPHA) {
            state.blend = Blend::alpha;
        } else if (src == D3DBLEND_INVDESTCOLOR) {
            state.blend = Blend::invert;
        } else if (src == D3DBLEND_CONSTANTCOLOR) {
            state.blend_color = color(r[D3DRS_BLENDCOLOR]);
            state.blend = Blend::constant;
        } else {
            unsupported("over source blend", src);
        }
    } else if (src == D3DBLEND_CONSTANTALPHA &&
               dst == D3DBLEND_INVCONSTANTALPHA) {
        state.blend_color = color(r[D3DRS_BLENDCOLOR]);
        state.blend = Blend::constant_alpha;
    } else if (src == D3DBLEND_INVSRCCOLOR && dst == D3DBLEND_SRCCOLOR) {
        state.blend = Blend::shade;
    } else {
        unsupported("destination blend", dst);
    }
}

frame::Texture SourceImages::resolve(const content::XprResource &page,
                                     std::span<const std::byte> colors)
{
    if (page.kind != content::ResourceKind::texture) {
        page.header.fail(0, "expected texture header");
    }
    const auto format = page.header.u32(12);
    const auto size = page.header.u32(16);
    const auto data = page.data.bytes();
    auto &copy = copies_[uintptr_t(page.header.bytes().data())];
    // Check the complete byte ranges even on repeated draws. Both can
    // change in place. libc++ ranges::equal emits a byte loop here on arm64.
    auto same = [](std::span<const std::byte> a, std::span<const std::byte> b) {
        return a.size() == b.size() &&
               (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
    };
    if (!copy.image || format != copy.format || size != copy.size ||
        !same(data, copy.data) || !same(colors, copy.colors)) {
        const auto decoded = content::texture_image(page, colors);
        // A texture's file has its smaller levels too. Some are not averages of
        // the first, and most chains end before a single texel. The chip
        // samples no level that is not there.
        const unsigned levels =
            (format & D3DFORMAT_MIPMAP_MASK) >> D3DFORMAT_MIPMAP_SHIFT;
        std::vector<std::vector<uint8_t>> smaller;
        for (unsigned level = 1; level < levels; ++level) {
            smaller.push_back(content::texture_image(page, colors, level).rgba);
        }
        const auto revision = copy.image ? copy.image->version.revision + 1 : 1;
        copy = {frame::make_texture(decoded.width, decoded.height, decoded.rgba,
                                    std::move(smaller), revision),
                format,
                size,
                {data.begin(), data.end()},
                {colors.begin(), colors.end()},
                true};
    }
    copy.used = true;
    return copy.image;
}

void DepthTextures::fill(const D3DResource &texture, Pass pass)
{
    kept_[&texture] = {std::move(pass), model_load(&texture)};
}

void DepthTextures::forget()
{
    kept_.clear();
    forgotten_ = models_loaded();
}

void DepthTextures::end_frame()
{
    std::erase_if(kept_, [](const auto &entry) {
        return entry.second.load != model_load(entry.first);
    });
}

DepthTextures::Pass DepthTextures::contents(D3DTexture &texture)
{
    const unsigned width = (texture.Size & D3DSIZE_WIDTH_MASK) + 1;
    const unsigned height =
        ((texture.Size & D3DSIZE_HEIGHT_MASK) >> D3DSIZE_HEIGHT_SHIFT) + 1;
    const unsigned load = model_load(&texture);
    const auto kept = kept_.find(&texture);
    if (kept != kept_.end() && kept->second.load == load) {
        const auto &pass = kept->second.pass;
        if (pass->width() != width || pass->height() != height) {
            unsupported("shadow buffer of another size", width);
        }
        return pass;
    }
    // The game never frees a depth texture that it made itself. Nothing says
    // what memory from the heap holds.
    if (load <= forgotten_) {
        unsupported("shadow buffer that no picture saw filled", width);
    }
    const unsigned row = ((texture.Size >> D3DSIZE_PITCH_SHIFT) + 1) *
                         D3DTEXTURE_PITCH_ALIGNMENT;
    if (row != width * 4) {
        unsupported("shadow buffer with room beside its rows", row);
    }
    const auto texels =
        model_resource(&texture).data.slice(0, size_t(row) * height);
    const unsigned word = texels.u32(0);
    for (size_t at = 0; at < texels.size(); at += 4) {
        if (texels.u32(at) != word) {
            unsupported("shadow buffer with a picture in its file", width);
        }
    }
    fill(texture,
         std::make_shared<const Frame>(
             Builder::depth_pass(
                 width, height, float(word >> 8) / DEPTH_D24_MAX, uint8_t(word))
                 .finish()));
    return kept_.at(&texture).pass;
}

ScreenTextures::Picture ScreenTextures::drawn(unsigned buffer) const
{
    const auto found = drawn_.find(buffer);
    return found == drawn_.end() ? nullptr : found->second;
}

void ScreenTextures::fill(const D3DResource &texture, Picture picture)
{
    kept_[&texture] = {std::move(picture), nullptr, model_load(&texture)};
}

void ScreenTextures::fill(const D3DResource &texture, Image image)
{
    kept_[&texture] = {nullptr, std::move(image), model_load(&texture)};
}

const ScreenTextures::Contents *
ScreenTextures::find(const D3DResource &texture) const
{
    const auto found = kept_.find(&texture);
    return found == kept_.end() || found->second.load != model_load(&texture)
               ? nullptr
               : &found->second;
}

ScreenTextures::Picture
ScreenTextures::contents(const D3DResource &texture) const
{
    const auto *found = find(texture);
    return found ? found->picture : nullptr;
}

ScreenTextures::Image ScreenTextures::image(const D3DResource &texture) const
{
    const auto *found = find(texture);
    return found ? found->image : nullptr;
}

void ScreenTextures::end_frame()
{
    std::erase_if(kept_, [](const auto &entry) {
        return entry.second.load != model_load(entry.first);
    });
}

void SourceImages::end_frame()
{
    depths.end_frame();
    screens.end_frame();
    std::erase_if(copies_,
                  [](const auto &entry) { return !entry.second.used; });
    for (auto &[address, copy] : copies_) {
        copy.used = false;
    }
}

namespace
{
bool samples(Combine operation)
{
    switch (operation) {
    case Combine::texture:
    case Combine::modulate:
    case Combine::blend_texture_alpha:
    case Combine::blend_factor_alpha:
    case Combine::multiply_add:
    case Combine::texture_factor:
    case Combine::texture_diffuse:
    case Combine::modulate_2x:
    case Combine::modulate_4x:
    case Combine::texture_factor_2x:
        return true;
    case Combine::current:
    case Combine::factor:
    case Combine::diffuse:
    case Combine::modulate_diffuse:
    case Combine::modulate_factor:
    case Combine::modulate_factor_2x:
    case Combine::current_2x:
    case Combine::current_4x:
        return false;
    }
    unsupported("combiner operand", unsigned(operation));
}

// The SDK substitutes the incoming channel for a missing texture but preserves
// the output shift. Disabled alpha comes from diffuse at the first stage and
// passes through unchanged thereafter.
Combine channel(const unsigned *s, unsigned op, bool first, bool bound)
{
    if (op == D3DTSS_ALPHAOP && s[op] == D3DTOP_DISABLE) {
        return first ? Combine::diffuse : Combine::current;
    }
    if (!bound && (s[op + 2] == D3DTA_TEXTURE || s[op + 3] == D3DTA_TEXTURE)) {
        switch (s[op]) {
        case D3DTOP_MODULATE4X:
            return Combine::current_4x;
        case D3DTOP_MODULATE2X:
            return Combine::current_2x;
        case D3DTOP_MODULATE:
        case D3DTOP_MULTIPLYADD:
            return Combine::current;
        }
    }
    const auto result = operation(s, op, first);
    return !bound && samples(result) ? Combine::current : result;
}

// Check every active stage before closing any pass that produces its input.
// The returned mask names only images that the combiners actually read.
unsigned plan_material(State &state, unsigned first)
{
    unsigned read = 0;
    for (unsigned i = 0; first + i < D3DTSS_MAXSTAGES; ++i) {
        const auto &s = D3D__TextureState[first + i];
        if (s[D3DTSS_COLOROP] == D3DTOP_DISABLE) {
            break;
        }
        auto &stage = state.stages[state.stage_count++];
        const auto *image = D3D__pDevice->textures[first + i];
        stage.rgb = channel(s, D3DTSS_COLOROP, first + i == 0, image);
        stage.alpha = channel(s, D3DTSS_ALPHAOP, first + i == 0, image);
        if (samples(stage.rgb) || samples(stage.alpha)) {
            if (static_cast<const D3DTexture *>(image)->Format &
                D3DFORMAT_CUBEMAP) {
                unsupported("cube texture", i);
            }
            read |= 1U << i;
        }
    }
    return read;
}

// The image of a file, or one that the game has written into a texture of its
// own, as ripple_texture_create does at the start. SourceImages compares the
// texels at each draw, so it sees when the game writes them again.
content::XprResource draw_resource(D3DResource *image)
{
    if (model_load(image)) {
        return model_resource(image);
    }
    unsigned bytes = 0;
    const auto *texels = written_texels(image, bytes);
    if (!texels) {
        unsupported("image that no file has", image->Data);
    }
    const auto *header = static_cast<const D3DTexture *>(image);
    return {content::ResourceKind::texture,
            {std::as_bytes(std::span{header, 1}), "texture of the game's"},
            {std::as_bytes(std::span{texels, bytes}), "texels of the game's"}};
}

void bind_material(SourceImages &images, State &state, unsigned first,
                   unsigned read, const SourceImages::Held &held)
{
    // Check samplers after the program has validated its inputs, and before
    // the first read can close a mirror or screen pass.
    for (unsigned i = 0; i < state.stage_count; ++i) {
        if (read & (1U << i)) {
            sample(state, i, first + i);
        }
    }
    for (unsigned i = 0; i < state.stage_count; ++i) {
        if (!(read & (1U << i))) {
            continue;
        }
        auto *image = D3D__pDevice->textures[first + i];
        if (const auto shown = held ? held(*image) : 0) {
            (i ? state.layer_snapshots[i - 1] : state.snapshot) = shown;
        } else if (image == screen_buffers[0].texture ||
                   image == screen_buffers[1].texture) {
            unsupported("image of the screen in the world", i);
        } else {
            (i ? state.layers[i - 1] : state.texture) =
                images.resolve(draw_resource(image));
        }
    }
}

bool shows_mirror(const D3DResource *texture);
} // namespace

void SourceImages::material(frame::State &state, unsigned first,
                            const Held &held)
{
    bind_material(*this, state, first, plan_material(state, first), held);
}

namespace
{
// A state that no draw carries across, and the value under which the chip draws
// what the picture shows. Dithering has no place here, although the game turns
// it on. The target keeps all eight bits of a channel.
struct Untranslated {
    unsigned state, plain;
    const char *name;
};
#define UNTRANSLATED(state, plain) {state, plain, #state}
constexpr unsigned smooth_shading = 0x1d01, clockwise_front = 0x900;
constexpr Untranslated draw_states[] = {
    UNTRANSLATED(D3DRS_ZFUNC, D3DCMP_LESSEQUAL),
    UNTRANSLATED(D3DRS_SHADEMODE, smooth_shading),
    UNTRANSLATED(D3DRS_DEPTHCLIPCONTROL, 1),
    UNTRANSLATED(D3DRS_WRAP0, 0),
    UNTRANSLATED(D3DRS_WRAP0 + 1, 0),
    UNTRANSLATED(D3DRS_WRAP0 + 2, 0),
    UNTRANSLATED(D3DRS_WRAP0 + 3, 0),
    UNTRANSLATED(D3DRS_FILLMODE, D3DFILL_SOLID),
    UNTRANSLATED(D3DRS_FRONTFACE, clockwise_front),
    UNTRANSLATED(D3DRS_LOGICOP, D3DLOGICOP_NONE),
    UNTRANSLATED(D3DRS_EDGEANTIALIAS, 0),
    UNTRANSLATED(D3DRS_YUVENABLE, 0),
};
constexpr Untranslated stage_states[] = {
    UNTRANSLATED(D3DTSS_MAXMIPLEVEL, 0),
    UNTRANSLATED(D3DTSS_COLORKEYOP, 0),
    UNTRANSLATED(D3DTSS_COLORSIGN, 0),
    UNTRANSLATED(D3DTSS_ALPHAKILL, 0),
    UNTRANSLATED(D3DTSS_RESULTARG, D3DTA_CURRENT),
};
#undef UNTRANSLATED

using Clip = std::array<float, 4>;

// The chip counts a depth bias in steps of its buffer of 24 bits. Metal counts
// in the last bit of a triangle's greatest depth, which is as large from a
// depth of one half on and smaller in front of it. Whether that touches a
// triangle that a side of the screen does not hide.
bool bias_falls_short(std::span<const Clip> places,
                      std::span<const uint32_t> elements,
                      Primitive primitive = Primitive::strip)
{
    const unsigned step = primitive == Primitive::triangles ? 3 : 1;
    for (size_t i = 2; i < elements.size(); i += step) {
        const auto triangle = elements.subspan(i - 2, 3);
        auto every = [&](auto test) {
            return std::ranges::all_of(
                triangle, [&](uint32_t at) { return test(places[at]); });
        };
        const bool joint = triangle[0] == triangle[1] ||
                           triangle[1] == triangle[2] ||
                           triangle[0] == triangle[2];
        const bool hidden = every([](const Clip &p) { return p[0] > p[3]; }) ||
                            every([](const Clip &p) { return p[0] < -p[3]; }) ||
                            every([](const Clip &p) { return p[1] > p[3]; }) ||
                            every([](const Clip &p) { return p[1] < -p[3]; }) ||
                            every([](const Clip &p) { return p[2] < 0; });
        if (!joint && !hidden &&
            every([](const Clip &p) { return 2 * p[2] < p[3]; })) {
            return true;
        }
    }
    return false;
}
} // namespace

namespace
{
// The texture that the chip draws into, or null for the screen. The surface of
// a mirror in the game's registry has no parent to name its texture.
const D3DTexture *drawn_texture()
{
    const auto *surface = D3D__pDevice->render_target;
    const auto mirror =
        std::ranges::find_if(mirror_targets, [&](const auto &target) {
            return target.used && target.color_item >= 0 &&
                   target.color_surface == surface;
        });
    return mirror != std::end(mirror_targets)
               ? mirror->color_texture
               : static_cast<const D3DTexture *>(surface->Parent);
}
} // namespace

void SourceFrame::material(frame::State &state, Builder &into, unsigned first)
{
    images_.material(state, first, [&](const D3DResource &texture) {
        if (&into == &picture_) {
            return resolve_image(texture);
        }
        if (&texture == drawn_texture()) {
            // This takes the texture as all draws before this one left it. The
            // game does not wait for the chip between them. What the chip reads
            // where one of them, or this draw itself, has just drawn has not
            // been compared with an Xbox.
            return into.snapshot();
        }
        const auto image = resolve_image(texture);
        if (image && mirror() == &into) {
            // A mirror's picture has to outlast this one.
            unsupported("copy of the screen in a mirror", first);
        }
        return image ? into.outer(image) : 0;
    });
}

namespace
{
bool reads_image(const State &state, unsigned stage)
{
    return stage ? state.layers[stage - 1] || state.layer_snapshots[stage - 1]
                 : state.texture || state.snapshot;
}
} // namespace

void SourceFrame::count_untranslated(const frame::State &state, unsigned first)
{
    unsigned read = 0;
    for (unsigned i = 0; first + i < D3DTSS_MAXSTAGES; ++i) {
        if (reads_image(state, i) || (!i && state.receiver)) {
            read |= 1U << (first + i);
        }
    }
    count_untranslated_of(state, read);
}

// Whether a texel without alpha, which this stage kills, leaves its pixel alone
// anyway, because the pixel's alpha is a product with it.
static bool kills_nothing_seen(const State &state, unsigned stage)
{
    return state.blend == Blend::alpha && !state.depth_write &&
           state.stencil == Stencil::keep && stage + 1 == state.stage_count &&
           state.stages[stage].alpha == Combine::texture_factor_2x;
}

void SourceFrame::count_untranslated_of(const frame::State &state,
                                        unsigned read, bool smooth_line)
{
    const auto &r = D3D__RenderState;
    const auto &device = *D3D__pDevice;
    for (const auto &s : draw_states) {
        const bool shown = smooth_line && s.state == D3DRS_EDGEANTIALIAS;
        if (!shown && r[s.state] != s.plain) {
            note(s.name, r[s.state], true);
        }
    }
    if (r[D3DRS_ZENABLE] == D3DZB_USEW) {
        note("D3DZB_USEW", D3DZB_USEW, true);
    }
    if (device.pixel_shader && !state.screen && !state.receiver &&
        !state.bend && !state.bump) {
        note("pixel shader", r[D3DRS_PSTEXTUREMODES], true);
    }
    for (const auto &s : stage_states) {
        for (unsigned i = 0; i < D3DTSS_MAXSTAGES; ++i) {
            // Slopes have the signs that this state gives.
            const bool shown =
                (s.state == D3DTSS_COLORSIGN &&
                 (i ? i == 1 && state.bump : state.bend.has_value())) ||
                (s.state == D3DTSS_ALPHAKILL && kills_nothing_seen(state, i));
            const auto value = D3D__TextureState[i][s.state];
            if ((read >> i & 1) && !shown && value != s.plain) {
                note(s.name, value, true);
                break;
            }
        }
    }
}

void SourceFrame::begin_submission(int turn, int task, unsigned primitive)
{
    const auto &device = *D3D__pDevice;
    const auto *target = device.render_target;
    current_ = {turn,
                task,
                target ? target->Data : 0,
                primitive,
                device.vertex_shader_handle,
                0};
    named_ = false;
}

void SourceFrame::note(const char *reason, unsigned value, bool approximation)
{
    current_.value = value;
    auto &loss = (approximation ? approximated_ : omitted_)[reason];
    ++loss.draws;
    if (!loss.first) {
        loss.first = current_;
    }
    named_ |= !approximation;
}

void SourceFrame::leave_out()
{
    if (!named_) {
        note("a draw without indices", current_.primitive);
    }
}

SourceFrame::SourceFrame(SourceImages &images) : images_(images)
{
    picture_.count();
    // A swap has already given the device the buffer of this picture. The
    // picture that was there goes.
    if (D3D__pDevice && D3D__pDevice->buffers[0]) {
        buffer_ = D3D__pDevice->buffers[0]->Data;
        images_.screens.drew(*buffer_, nullptr);
    }
}

void SourceFrame::clear(unsigned argb)
{
    picture_.clear(color(argb));
}

namespace
{
bool writes_nothing()
{
    const auto &r = D3D__RenderState;
    return !r[D3DRS_COLORWRITEENABLE] && !r[D3DRS_ZWRITEENABLE] &&
           !r[D3DRS_STENCILENABLE];
}
} // namespace

// Whether the picture took the draw. What the chip shows for a number that no
// picture can have is not known, so go on without the draw and name it.
template <class Draw> bool SourceFrame::numbers_good(Draw draw)
{
    try {
        return draw();
    } catch (const BadNumber &) {
        note("a number that no picture can have", 0);
        return false;
    }
}

// The same for a draw that may also ask for a state that no picture has.
template <class Draw> bool SourceFrame::attempt(Draw draw)
{
    try {
        return numbers_good(draw);
    } catch (const Unsupported &lost) {
        note(lost.state, lost.value);
        return false;
    }
}

bool SourceFrame::strip(std::span<const uint16_t> indices)
{
    if (writes_nothing()) {
        ++skipped_;
        return false;
    }
    seal();
    return attempt([&] {
        draw(picture_, indices);
        return true;
    });
}

bool SourceFrame::test_strip(std::span<const uint16_t> indices)
{
    if (!writes_nothing() || tests_.empty() || tests_.back().report) {
        return false;
    }
    // src/stage/piece/glare.cpp queues its first test to come before all else.
    tests_.back().whole = draw_queue_buckets[DRAW_GROUP_FRAME] == DRAW_FIRST;
    return attempt([&] {
        draw(picture_, indices);
        return true;
    });
}

namespace
{
// The first level of the game's shadow buffer that the chip draws into with
// this target, if it is one of them.
std::optional<D3DSurface> shadow_buffer(const DrawTarget &target)
{
    const std::pair<D3DTexture *, D3DSurface *> buffers[]{
        {focus_shadow_texture, focus_color_target},
        {caster_shadow_texture, caster_color_target}};
    std::optional<D3DSurface> found;
    for (const auto &[texture, colors] : buffers) {
        if (!texture || !colors || (found && found->Parent == texture)) {
            continue;
        }
        D3DSurface level{};
        level.Data = texture->Data;
        level.Format = texture->Format;
        level.Size = texture->Size;
        level.Parent = texture;
        const DrawTarget own{surface_pitch(&level) << 16 |
                                 (surface_pitch(colors) & 0xffff),
                             colors->Data, level.Data};
        if (own != target) {
            continue;
        }
        if (found) {
            // Each model counts its own data from zero.
            unsupported("clear of one of two shadow buffers", level.Data);
        }
        found = level;
    }
    return found;
}

// The texture for a copy of the screen whose first level the chip draws into
// with this target, if it is one. The game gives them no depth buffer, and the
// SDK then sends the pitch of the last one. That tells them from a mirror of
// this size.
D3DTexture *screen_texture(const DrawTarget &target)
{
    auto drawn = [&](const D3DTexture *texture) {
        if (!texture) {
            return false;
        }
        D3DSurface level{};
        level.Format = texture->Format;
        level.Size = texture->Size;
        const DrawTarget own{D3D__pDevice->depth_pitch << 16 |
                                 (surface_pitch(&level) & 0xffff),
                             texture->Data, 0};
        return own == target;
    };
    for (const auto &buffer : screen_buffers) {
        if (drawn(buffer.texture)) {
            return buffer.texture;
        }
    }
    for (const auto &dock : docks) {
        if (drawn(dock.pass.texture)) {
            return dock.pass.texture;
        }
    }
    return nullptr;
}

// A mirror can be cleared and left before the next draw. Match its own
// surfaces in the registry when the device has already switched targets.
const D3DTexture *mirror_texture(const DrawTarget &target)
{
    auto matches = [&](D3DSurface *colors, D3DSurface *depth) {
        return colors && depth && colors->Data == target.color &&
               depth->Data == target.depth &&
               target.pitches == (surface_pitch(depth) << 16 |
                                  (surface_pitch(colors) & 0xffff));
    };
    const auto &device = *D3D__pDevice;
    if (matches(device.render_target, device.depth_buffer)) {
        return device.render_target != device.buffers[0] ? drawn_texture()
                                                         : nullptr;
    }
    const D3DTexture *found = nullptr;
    for (const auto &mirror : mirror_targets) {
        if (mirror.used && mirror.color_item >= 0 && mirror.color_texture &&
            matches(mirror.color_surface, mirror.depth_surface)) {
            if (found && found != mirror.color_texture) {
                unsupported("ambiguous mirror clear", target.color);
            }
            found = mirror.color_texture;
        }
    }
    return found;
}

unsigned texture_width(const D3DTexture &texture)
{
    D3DSurface level{};
    level.Format = texture.Format;
    level.Size = texture.Size;
    return surface_width(&level);
}

unsigned texture_height(const D3DTexture &texture)
{
    D3DSurface level{};
    level.Format = texture.Format;
    level.Size = texture.Size;
    return surface_height(&level);
}
} // namespace

void SourceFrame::commands(const volatile unsigned *at,
                           const volatile unsigned *end)
{
    // The first caster takes the clear. It is still here if the last draw was
    // of another kind.
    if (cleared_ && shadow_buffer(cleared_->target)) {
        unsupported("other than a caster's in a shadow buffer",
                    cleared_->target.depth);
    }
    cleared_.reset();
    for (const auto &command : capture_commands(at, end, target_)) {
        if (const auto *target = std::get_if<DrawTarget>(&command)) {
            if (cleared_) {
                if (const auto buffer = shadow_buffer(cleared_->target)) {
                    begin(*buffer, *cleared_);
                    seal();
                }
                cleared_.reset();
            }
            target_ = *target;
            continue;
        }
        if (const auto *test = std::get_if<Visibility>(&command)) {
            if (!test->report) {
                tests_.emplace_back();
            } else if (!tests_.empty()) {
                // A picture can begin within a test.
                tests_.back().report = test->report;
            }
            continue;
        }
        const auto &clear = std::get<SurfaceClear>(command);
        if (clear.flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) {
            cleared_ = clear;
        }
        if (!(clear.flags & D3DCLEAR_TARGET)) {
            continue;
        }
        if (const auto *shown = mirror_texture(clear.target)) {
            begin_mirror(*shown, clear);
            continue;
        }
        auto *texture = screen_texture(clear.target);
        if (!texture) {
            continue;
        }
        const auto width = texture_width(*texture);
        const auto height = texture_height(*texture);
        lose(*texture);
        if (clear.columns != (width - 1) << 16 || clear.rows != (height - 1)
                                                                    << 16) {
            continue;
        }
        Builder plain(width, height);
        plain.clear(color(clear.argb));
        images_.screens.fill(*texture,
                             std::make_shared<const Frame>(plain.finish()));
    }
}

void SourceFrame::begin_mirror(const D3DTexture &texture,
                               const SurfaceClear &clear)
{
    lose(texture);
    const auto width = texture_width(texture), height = texture_height(texture);
    constexpr unsigned whole = D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    constexpr unsigned farthest = unsigned(DEPTH_D24_MAX) << 8; // and no marks
    if (clear.columns != (width - 1) << 16 ||
        clear.rows != (height - 1) << 16 || (clear.flags & whole) != whole ||
        clear.value != farthest) {
        ++omitted_["clear of part of a mirror"].draws;
        return;
    }
    Builder begun(width, height);
    begun.clear(color(clear.argb));
    auto &held = held_[&texture];
    held.builder.emplace(std::move(begun));
    held.mirror = true;
}

Builder *SourceFrame::mirror()
{
    const auto held = held_.find(drawn_texture());
    return held != held_.end() && held->second.mirror && held->second.builder
               ? &*held->second.builder
               : nullptr;
}

// A clear of all of a depth texture begins the pass that fills it.
void SourceFrame::begin(const D3DSurface &target, const SurfaceClear &clear)
{
    const auto format =
        (target.Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
    if (format != D3DFMT_D24S8 && format != D3DFMT_LIN_D24S8) {
        unsupported("format of a depth texture", format);
    }
    const unsigned width = surface_width(&target);
    const unsigned height = surface_height(&target);
    constexpr unsigned whole = D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    if ((clear.flags & whole) != whole || clear.columns != (width - 1) << 16 ||
        clear.rows != (height - 1) << 16) {
        unsupported("clear of part of a depth texture", clear.flags);
    }
    seal();
    pass_.emplace(target.Parent,
                  Builder::depth_pass(width, height,
                                      float(clear.value >> 8) / DEPTH_D24_MAX,
                                      uint8_t(clear.value)));
}

bool SourceFrame::depth_strip(std::span<const uint16_t> indices)
{
    const auto &device = *D3D__pDevice;
    const auto *target = device.depth_buffer;
    if (device.render_target == device.buffers[0] || !target ||
        !target->Parent || D3D__RenderState[D3DRS_COLORWRITEENABLE]) {
        return false;
    }
    const unsigned width = surface_width(target);
    const unsigned height = surface_height(target);
    const auto &view = device.viewport;
    if (view.X || view.Y || view.Width != width || view.Height != height ||
        view.MinZ != 0 || view.MaxZ != 1) {
        unsupported("view of part of a depth texture", view.Width);
    }
    if (cleared_) {
        begin(*target, *cleared_);
        cleared_.reset();
    } else if (!pass_ || pass_->texture != target->Parent) {
        // Whatever an earlier frame left there is still in the texture.
        unsupported("depth texture that was not cleared", width);
    }
    // The game aims the focus buffer by the parts that its last pass drew.
    // Where there were none the view has no width, and its scale is infinite.
    // What the chip fills then is not known.
    const auto &lens = matrix(device.transforms[D3DTS_PROJECTION]);
    if (!std::ranges::all_of(lens, [](float x) { return std::isfinite(x); })) {
        note("D3DTS_PROJECTION", width);
        return true;
    }
    numbers_good([&] {
        draw(pass_->builder, indices);
        return true;
    });
    return true;
}

void SourceFrame::seal()
{
    if (pass_) {
        auto pass = std::make_shared<const Frame>(pass_->builder.finish());
        depth_images_[pass_->texture] = {picture_.depth_image(pass), false};
        images_.depths.fill(*pass_->texture, std::move(pass));
        pass_.reset();
    }
}

namespace
{
// A buffer holds the vertices of many strips. These are one strip's alone, from
// the first that it names to the last, with the elements counted from there.
struct Strip {
    const unsigned char *data;
    unsigned stride;
    size_t count;
    std::vector<uint32_t> elements;
    std::vector<uint16_t> offsets;

    explicit Strip(std::span<const uint16_t> indices)
    {
        const auto &stream = vertex_streams[0];
        stride = stream.stride;
        if (indices.size() < 3 || !stream.buffer || !stride) {
            unsupported("indexed strip", stride);
        }
        const auto [least, most] =
            std::minmax_element(indices.begin(), indices.end());
        const size_t first = *least, end = *most + size_t(1);
        const size_t size = stream.offset + end * stride;
        if (size > UINT32_MAX) {
            unsupported("vertex range", stride);
        }
        data = vertex_data(stream.buffer, unsigned(size)) + stream.offset +
               first * stride;
        count = end - first;
        elements.reserve(indices.size());
        if (count <= indices.size()) {
            for (const auto index : indices) {
                elements.push_back(index - uint32_t(first));
            }
            return;
        }
        // More vertices than references guarantees a gap. Never transform
        // the intervening bytes. Repeated indices still join the same corners.
        std::vector<uint32_t> remap(count, UINT32_MAX);
        offsets.reserve(indices.size());
        for (const auto index : indices) {
            const auto offset = uint16_t(index - first);
            auto &element = remap[offset];
            if (element == UINT32_MAX) {
                element = uint32_t(offsets.size());
                offsets.push_back(offset);
            }
            elements.push_back(element);
        }
        count = offsets.size();
    }
};

// The chip cuts a position on the target where this cannot round as it does.
// Leave out the SDK's 1/32, which only serves that. A corner on the screen then
// lies within 1/32 of a pixel of the chip's.
constexpr float rounding = SCREEN_OFFSET_BIAS - 0.5F;

// The viewport adds the SDK's offset after the division by w.
void add_screen_offset(frame::Matrix &clip, const Builder &into)
{
    const auto offset = screen_offset();
    for (size_t i = 0; i < 16; i += 4) {
        auto *row = &clip[i];
        row[0] += 2 * (offset[0] - rounding) / into.width() * row[3];
        row[1] -= 2 * (offset[1] - rounding) / into.height() * row[3];
    }
}

// The camera's view and lens, as a draw needs them.
frame::Matrix lens(const Builder &into)
{
    const auto &t = D3D__pDevice->transforms;
    auto lens = product(t[D3DTS_VIEW], t[D3DTS_PROJECTION]);
    add_screen_offset(lens, into);
    return lens;
}

// The chip blends one matrix more than a vertex has weights, in its modes 1 and
// 3. It still does after a model that asked for it, for vertices that bring
// none. The game then gives it the same matrix each time, so that no weight
// matters.
void check_blend(unsigned bones)
{
    const auto blend = D3D__RenderState[D3DRS_VERTEXBLEND];
    const unsigned blended = blend == 0 ? 1 : blend == 1 ? 2 : 3;
    if (blended == 3 && blend != 3) {
        unsupported("vertex blend", blend);
    }
    const auto *world = D3D__pDevice->transforms + D3DTS_WORLD;
    bool alike = bones == 1;
    for (unsigned i = 1; i < blended; ++i) {
        alike &= std::memcmp(world, world + i, sizeof *world) == 0;
    }
    if (blended != bones && !alike) {
        unsupported("vertex blend", blend);
    }
}

// The inputs that a vertex program reads, in the first stream.
class ProgramInputs
{
  public:
    ProgramInputs(const VertexProgram &program, unsigned stride)
    {
        const auto &shader = *D3D__pDevice->vertex_shader;
        for (unsigned i = 0; i < VertexProgram::inputs; ++i) {
            if (!program.reads(i)) {
                continue;
            }
            const unsigned from = vertex_input_maps[VERTEX_INPUTS + i];
            if (from >= VERTEX_INPUTS) {
                unsupported("input of a vertex program", i);
            }
            const auto &input = shader.inputs[from];
            const unsigned count = VERTEX_FORMAT_COUNT(input.format);
            const bool color = input.format == D3DVSDT_D3DCOLOR;
            const size_t bytes =
                color ? sizeof(D3DCOLOR) : count * sizeof(float);
            if (!count || count > 4 ||
                (!color && input.format != VERTEX_FORMAT_FLOATS(count)) ||
                input.stream || input.offset + bytes > stride) {
                unsupported("input of a vertex program", i);
            }
            found_.push_back({i, input.offset, bytes, color});
        }
    }
    // The chip completes a short input with 0, 0 and 1.
    void load(const unsigned char *data, unsigned lane,
              VertexProgram::Registers &to) const
    {
        for (const auto &input : found_) {
            Register value{0, 0, 0, 1};
            if (input.color) {
                unsigned packed;
                std::memcpy(&packed, data + input.offset, sizeof packed);
                value = color(packed);
            } else {
                std::memcpy(value.data(), data + input.offset, input.bytes);
            }
            to.input(lane, input.which, value);
        }
    }

  private:
    struct Input {
        unsigned which, offset;
        size_t bytes;
        bool color;
    };
    std::vector<Input> found_;
};

// How a receiver looks into its shadow buffer. The comparison names the depth
// of the buffer first, so a texel answers one where no caster is nearer to the
// light than the point, and the white border answers one as well.
void check_shadow_lookup(const D3DTexture &texture)
{
    // Only the coordinates of a linear texture count its texels.
    const auto format =
        (texture.Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
    if (format != D3DFMT_LIN_D24S8) {
        unsupported("format of a shadow buffer", format);
    }
    const auto &s = D3D__TextureState[0];
    if (D3D__RenderState[D3DRS_SHADOWFUNC] != D3DCMP_GREATEREQUAL) {
        unsupported("shadow comparison", D3D__RenderState[D3DRS_SHADOWFUNC]);
    }
    for (auto address : {s[D3DTSS_ADDRESSU], s[D3DTSS_ADDRESSV]}) {
        if (address != D3DTADDRESS_BORDER) {
            unsupported("texture address of a shadow buffer", address);
        }
    }
    if (s[D3DTSS_BORDERCOLOR] != 0xffffffff) {
        unsupported("border of a shadow buffer", s[D3DTSS_BORDERCOLOR]);
    }
    for (auto filter : {s[D3DTSS_MINFILTER], s[D3DTSS_MAGFILTER]}) {
        if (filter != D3DTEXF_LINEAR) {
            unsupported("texture filter of a shadow buffer", filter);
        }
    }
}
} // namespace

namespace
{
// A vertex where the chip cuts it to the view.
struct Placed {
    Clip at;
    float away; // from the eye
    VertexColors colors;
};
} // namespace

// Vertices that a draw names or brings, in the order of the memory they are in.
struct SourceFrame::Vertices {
    const unsigned char *data;
    unsigned stride;
    size_t count;
    std::span<const uint16_t> offsets{};

    const unsigned char *at(size_t index) const
    {
        return data + (offsets.empty() ? index : offsets[index]) * stride;
    }

    // Take each to the target with the lens that its picture has.
    std::vector<Placed> placed(const Builder &into) const;
};

bool SourceFrame::program_strip(std::span<const uint16_t> indices)
{
    auto &device = *D3D__pDevice;
    if (!device.vertex_shader_handle) {
        // focus_states_set turns the shader off for a run without coordinates
        // in a texture, and the game draws the run all the same. The chip then
        // reads no position for any vertex, and nothing has an area.
        return false;
    }
    const bool receives =
        device.pixel_shader && device.pixel_shader == shadow_pixel_shader;
    const auto from = device.vertex_shader_address;
    const auto program = VertexProgram::decode(
        std::span(device.program[0], std::size(device.program) * 4)
            .subspan(std::min<size_t>(from, std::size(device.program)) * 4));
    if (!program) {
        note(receives ? "vertex program of a shadow receiver"
                      : "vertex program",
             from);
        return false;
    }
    if (!receives) {
        return attempt([&] {
            return device.pixel_shader ? draw_bent(*program, indices)
                                       : draw_program(*program, indices);
        });
    }
    seal();
    auto *texture = static_cast<D3DTexture *>(device.textures[0]);
    if (!texture) {
        unsupported("shadow receiver without a buffer", from);
    }
    check_shadow_lookup(*texture);
    auto image = depth_images_.find(texture);
    if (image == depth_images_.end()) {
        const DepthImage kept{
            picture_.depth_image(images_.depths.contents(*texture)), true};
        image = depth_images_.emplace(texture, kept).first;
    }
    const float columns = (texture->Size & D3DSIZE_WIDTH_MASK) + 1;
    const float rows =
        ((texture->Size & D3DSIZE_HEIGHT_MASK) >> D3DSIZE_HEIGHT_SHIFT) + 1;

    State state;
    coverage(state);
    output(state);
    // The combiners add no fog. shadow_resources_create gives a constant to the
    // first, third and fourth of them, and D3DRS_PSCONSTANT0_0 has the values.
    const auto *constants = &D3D__RenderState[D3DRS_PSCONSTANT0_0];
    auto rgb = [](unsigned argb) {
        const auto c = color(argb);
        return std::array{c[0], c[1], c[2]};
    };
    state.receiver.emplace(image->second.id, rgb(constants[3]),
                           rgb(constants[0]), rgb(constants[2]));
    state.filter = Filter::linear;
    count_untranslated(state);

    Strip strip(indices);
    auto vertices = run_program(
        *program, {strip.data, strip.stride, strip.count, strip.offsets},
        [&](frame::Vertex &v, const VertexProgram::Registers &registers,
            unsigned lane) {
            // The program counts texels and steps of depth.
            const auto seen = registers.coordinates(lane);
            v.extra_uv = {seen[0] / columns, seen[1] / rows,
                          seen[2] / DEPTH_D24_MAX, seen[3]};
        });
    for (const auto &v : vertices) {
        if (!std::ranges::all_of(v.extra_uv,
                                 [](float x) { return std::isfinite(x); })) {
            // The buffer's view was infinite, as in depth_strip.
            note("RECEIVER_CONSTANT_TEXELS", from);
            return false;
        }
    }
    return numbers_good([&] {
        draw_placed(state, std::move(vertices), std::move(strip.elements));
        return true;
    });
}

template <class Take>
std::vector<frame::Vertex>
SourceFrame::run_program(const VertexProgram &program, const Vertices &from,
                         Take take) const
{
    // The program itself takes clip space to the target, by two constants that
    // the SDK sets with the viewport.
    constexpr unsigned viewport_scale = 58, viewport_offset = 59;
    const auto &device = *D3D__pDevice;
    if (device.flags & DEVICE_VIEWPORT_HELD) {
        unsupported("viewport beside a program's constants", device.flags);
    }
    screen_offset();
    VertexProgram::Registers registers;
    static_assert(std::size(vertex_shader_constants) ==
                  VertexProgram::constants);
    for (unsigned i = 0; i < VertexProgram::constants; ++i) {
        registers.constant(i, std::to_array(vertex_shader_constants[i]));
    }
    Register offset, scale;
    viewport_offset_and_scale(offset.data(), scale.data());
    registers.constant(viewport_offset, offset);
    registers.constant(viewport_scale, scale);

    const ProgramInputs inputs(program, from.stride);
    std::vector<frame::Vertex> vertices(from.count);
    for (size_t i = 0; i < vertices.size(); ++i) {
        const unsigned lane = i % VertexProgram::lanes;
        if (!lane) {
            // The last group can be short. Its other lanes run to no effect.
            const auto left = vertices.size() - i;
            for (unsigned n = 0; n < VertexProgram::lanes && n < left; ++n) {
                inputs.load(from.at(i + n), n, registers);
            }
            program.run(registers);
        }
        auto &v = vertices[i];
        const auto at = registers.position(lane);
        // Metal divides by the last number again, and draws nothing that lies
        // behind the eye.
        const float w = at[3];
        v.x = (2 * (at[0] - rounding) / picture_.width() - 1) * w;
        v.y = (1 - 2 * (at[1] - rounding) / picture_.height()) * w;
        v.z = at[2] / device.scale_z * w;
        v.rhw = w;
        take(v, registers, lane);
    }
    return vertices;
}

void SourceFrame::draw_placed(const State &state,
                              std::vector<frame::Vertex> vertices,
                              std::vector<uint32_t> elements)
{
    if (state.depth_offset.steps != 0) {
        std::vector<Clip> places;
        places.reserve(vertices.size());
        for (const auto &v : vertices) {
            places.push_back({v.x, v.y, v.z, v.rhw});
        }
        if (bias_falls_short(places, elements)) {
            note("D3DRS_ZBIAS", D3D__RenderState[D3DRS_ZBIAS], true);
        }
    }
    picture_.draw_mesh(state, std::make_shared<const MeshData>(
                                  std::move(vertices), std::move(elements)));
}

namespace
{
// Whether the game draws the picture of a mirror into this texture.
bool shows_mirror(const D3DResource *texture)
{
    return texture && std::ranges::any_of(mirrors, [&](const Mirror &mirror) {
               return mirror.used && mirror.mirror_target &&
                      mirror.mirror_target->color_texture == texture;
           });
}

} // namespace

// What a pixel shader makes of an image that a map of slopes on the first stage
// bends. Its one combiner passes the color of the image on.
struct BentLook {
    unsigned image; // the stage that has it
    // Whether what a mirror sees, on the second stage, takes the place of a
    // part of it. The alpha of the fourth stage's image says how large a part.
    // The map bends these two as well.
    bool mirrored = false;
    bool fogged = false;
    // How the first stage of the frame makes the alpha.
    Combine alpha = Combine::texture;
    // Whether the alpha of the image on the third stage then scales it.
    bool masked = false;
    // Whether the alpha of a vertex is the blue of its color.
    bool blue = false;
};

namespace
{
// Whether the pixel shader is that of water with a mirror. Its combiners take
// the alpha of the fourth image as the mirror's share, and the last step lays
// the fog over the rest alone.
bool mirrored_look()
{
    constexpr unsigned alpha = PS_CHANNEL_ALPHA, zero = PS_REGISTER_ZERO;
    constexpr unsigned sign = PS_INPUTMAPPING_SIGNED_IDENTITY;
    constexpr unsigned share = (PS_REGISTER_T0 + 3) | alpha;
    constexpr auto to = [](unsigned output) {
        return PS_COMBINEROUTPUTS(output, PS_REGISTER_DISCARD,
                                  PS_REGISTER_DISCARD, 0);
    };
    const auto &r = D3D__RenderState;
    return (r[D3DRS_PSCOMBINERCOUNT] & 255) == 2 &&
           r[D3DRS_PSTEXTUREMODES] ==
               PS_TEXTUREMODES(
                   PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_BUMPENVMAP,
                   PS_TEXTUREMODES_BUMPENVMAP, PS_TEXTUREMODES_BUMPENVMAP) &&
           !r[D3DRS_PSINPUTTEXTURE] &&
           r[D3DRS_PSRGBINPUTS0] ==
               PS_COMBINERINPUTS(share | sign, (PS_REGISTER_T0 + 1) | sign,
                                 zero, zero) &&
           r[D3DRS_PSRGBOUTPUTS0] == to(PS_REGISTER_R0) &&
           r[D3DRS_PSRGBINPUTS0 + 1] ==
               PS_COMBINERINPUTS((PS_REGISTER_T0 + 2) | sign,
                                 share | PS_INPUTMAPPING_UNSIGNED_INVERT, zero,
                                 zero) &&
           r[D3DRS_PSRGBOUTPUTS0 + 1] == to(PS_REGISTER_R1) &&
           r[D3DRS_PSFINALCOMBINERINPUTSABCD] ==
               PS_COMBINERINPUTS(PS_REGISTER_FOG | alpha, PS_REGISTER_R1,
                                 PS_REGISTER_FOG, PS_REGISTER_R0) &&
           r[D3DRS_PSFINALCOMBINERINPUTSEFG] ==
               PS_COMBINERINPUTS(zero, zero, (PS_REGISTER_T0 + 2) | alpha,
                                 PS_FINALCOMBINERSETTING_CLAMP_SUM);
}

// The words are the ones that reflector_pair_screen_acquire gives the chip for
// water, and distortion_pixel_shader_create and
// distortion_two_stage_pixel_shader_create for the ripples around a drop and in
// some effects. ripple_pixel_shader_create has the ones of a shock wave. Those
// of reflector_pair_mirror_and_screen_acquire are in mirrored_look. Returns
// nothing for a shader that does anything else.
std::optional<BentLook> bent_look()
{
    if (mirrored_look()) {
        return BentLook{.image = 2, .mirrored = true, .fogged = true};
    }
    constexpr unsigned alpha = PS_CHANNEL_ALPHA, zero = PS_REGISTER_ZERO;
    constexpr unsigned to_r0 = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    const auto &r = D3D__RenderState;
    auto mode = [&](unsigned stage) {
        return r[D3DRS_PSTEXTUREMODES] >> 5 * stage & 31;
    };
    const auto rgb = r[D3DRS_PSRGBINPUTS0];
    const auto image = rgb >> 24 & ~unsigned(PS_INPUTMAPPING_SIGNED_IDENTITY);
    BentLook look{image - PS_REGISTER_T0};
    if ((r[D3DRS_PSCOMBINERCOUNT] & 255) != 1 || look.image - 1 > 2 ||
        mode(0) != PS_TEXTUREMODES_PROJECT2D ||
        mode(look.image) != PS_TEXTUREMODES_BUMPENVMAP ||
        r[D3DRS_PSINPUTTEXTURE] || r[D3DRS_PSRGBOUTPUTS0] != to_r0 ||
        (rgb & 0xffffff) != PS_COMBINERINPUTS(0, PS_REGISTER_ONE, zero, zero)) {
        return {};
    }
    // The final combiner lays the fog over the color, or leaves it alone.
    const auto color = r[D3DRS_PSFINALCOMBINERINPUTSABCD];
    look.fogged =
        color == PS_COMBINERINPUTS(PS_REGISTER_FOG | alpha, PS_REGISTER_R0,
                                   PS_REGISTER_FOG, zero);
    if (!look.fogged &&
        color !=
            PS_COMBINERINPUTS(PS_REGISTER_ONE, PS_REGISTER_R0, zero, zero) &&
        color !=
            PS_COMBINERINPUTS(zero, PS_REGISTER_R0, PS_REGISTER_R0, zero)) {
        return {};
    }
    const auto shown = r[D3DRS_PSFINALCOMBINERINPUTSEFG];
    auto shows = [&](unsigned from) {
        return shown == PS_COMBINERINPUTS(zero, zero, from | alpha,
                                          PS_FINALCOMBINERSETTING_CLAMP_SUM);
    };
    if (shows(image)) {
        return look;
    }
    // The combiner scales one alpha by the constant's.
    auto scales = [&](unsigned from) {
        return r[D3DRS_PSALPHAINPUTS0] ==
               PS_COMBINERINPUTS(PS_REGISTER_C0 | alpha, from | alpha,
                                 zero | alpha, zero | alpha);
    };
    if (!shows(PS_REGISTER_R0) || r[D3DRS_PSALPHAOUTPUTS0] != to_r0) {
        return {};
    }
    // An input of the alpha without PS_CHANNEL_ALPHA is the blue.
    if (r[D3DRS_PSALPHAINPUTS0] == PS_COMBINERINPUTS(PS_REGISTER_ONE | alpha,
                                                     PS_REGISTER_V0, zero,
                                                     zero)) {
        look.alpha = Combine::diffuse;
        look.blue = true;
        return look;
    }
    look.masked = look.image != 2 && mode(2) == PS_TEXTUREMODES_PROJECT2D &&
                  scales(PS_REGISTER_T0 + 2);
    if (!look.masked && !scales(PS_REGISTER_V0)) {
        return {};
    }
    look.alpha = look.masked ? Combine::factor : Combine::modulate_factor;
    return look;
}
} // namespace

// Give a stage of the frame the image of one of the chip's.
void SourceFrame::image(State &state, unsigned stage, unsigned from)
{
    auto *texture = D3D__pDevice->textures[from];
    if (!texture) {
        unsupported("pixel shader without an image", from);
    }
    if (const auto shown = resolve_image(*texture)) {
        (stage ? state.layer_snapshots[stage - 1] : state.snapshot) = shown;
    } else if (shows_mirror(texture)) {
        unsupported("image of a mirror", from);
    } else if (texture == screen_buffers[0].texture ||
               texture == screen_buffers[1].texture) {
        unsupported("image of the screen in the world", from);
    } else {
        (stage ? state.layers[stage - 1] : state.texture) =
            images_.resolve(draw_resource(texture));
    }
    sample(state, stage, from);
}

// The chip keeps each color of a vertex between 0 and 1.
static Register cut(Register color)
{
    for (auto &part : color) {
        part = std::fmin(std::fmax(part, 0), 1);
    }
    return color;
}

// The chip's stages of a mask and of a mirror under a map of slopes, and the
// frame's stage for the map, which the chip has on its first.
constexpr unsigned bent_mask = 2, bent_seen = 1, bent_share = 3, bent_map = 3;

unsigned SourceFrame::bend(State &state, const BentLook &look)
{
    const auto &device = *D3D__pDevice;
    image(state, 0, look.image);
    state.factor = color(D3D__RenderState[D3DRS_PSCONSTANT0_0]);
    state.stage_count = 1;
    state.stages[0].rgb = Combine::texture;
    state.stages[0].alpha = look.alpha;
    unsigned read = 1U | 1U << look.image;
    if (look.masked) {
        image(state, 1, bent_mask);
        state.stage_count = 2;
        state.stages[1].alpha = Combine::modulate;
        read |= 1U << bent_mask;
    }
    if (look.mirrored) {
        if (device.textures[bent_seen]) {
            image(state, 1, bent_seen);
        } else {
            // The game shows no mirror from under water. This takes a stage
            // without a texture as black, which has not been compared with an
            // Xbox.
            static const auto black =
                make_texture(1, 1, std::to_array<uint8_t>({0, 0, 0, 255}));
            state.layers[0] = black;
        }
        image(state, 2, bent_share);
        state.stage_count = 3;
        read |= 1U << bent_seen | 1U << bent_share;
    }

    // The chip takes the slopes from blue and green, where V8U8 and L6V5U5 have
    // them. The decoded image has them in red and green.
    image(state, bent_map, 0);
    const auto &slopes = static_cast<const D3DTexture &>(*device.textures[0]);
    const auto format =
        (slopes.Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
    if (!state.layers[bent_map - 1] ||
        (format != D3DFMT_V8U8 && format != D3DFMT_R6G5B5)) {
        unsupported("format of a map of slopes", format);
    }
    // It mixes texels as numbers without a sign unless this state gives them
    // one. A texel alone comes out the same either way.
    constexpr unsigned long both = D3DTSIGN_GSIGNED | D3DTSIGN_BSIGNED;
    if ((D3D__TextureState[0][D3DTSS_COLORSIGN] & both) != both &&
        state.stage_filter[bent_map] != Filter::nearest) {
        unsupported("filter over slopes without a sign", format);
    }
    const auto by = [](unsigned stage) {
        const auto *s = D3D__TextureState[stage];
        return std::array{bits_float(s[D3DTSS_BUMPENVMAT00]),
                          bits_float(s[D3DTSS_BUMPENVMAT01]),
                          bits_float(s[D3DTSS_BUMPENVMAT10]),
                          bits_float(s[D3DTSS_BUMPENVMAT11])};
    };
    state.bend.emplace(by(look.image));
    if (look.mirrored) {
        state.bend->mirror.emplace(by(bent_seen), by(bent_share));
    }
    return read;
}

// A program beside a pixel shader that shows an image through a map of slopes,
// as the surface of water and the ripples around a drop show a copy of the
// screen.
bool SourceFrame::draw_bent(const VertexProgram &program,
                            std::span<const uint16_t> indices)
{
    const auto &r = D3D__RenderState;
    const auto look = bent_look();
    // The game never has blue for the alpha beside a program.
    if (!look || look->blue) {
        unsupported("pixel shader beside a vertex program", 0);
    }
    State state;
    coverage(state);
    output(state);
    if (look->fogged && r[D3DRS_FOGENABLE]) {
        // Without a mode the program's number is the share of the color.
        const auto mode = r[D3DRS_FOGTABLEMODE];
        if (mode != D3DFOG_NONE || !program.sets_fog()) {
            unsupported("fog of a vertex program", mode);
        }
        state.fog = Fog{color(r[D3DRS_FOGCOLOR]), D3DFOG_NONE, 0, 0, 0};
    }
    const unsigned read = bend(state, *look);

    Strip strip(indices);
    auto vertices = run_program(
        program, {strip.data, strip.stride, strip.count, strip.offsets},
        [&](frame::Vertex &v, const VertexProgram::Registers &registers,
            unsigned lane) {
            auto at = [&](unsigned from) {
                const auto place = registers.coordinates(lane, from);
                if (place[3] != 1) {
                    unsupported("projected coordinates of a program", from);
                }
                return Pair{place[0], place[1]};
            };
            place(v, 0, at(look->image));
            if (look->masked) {
                place(v, 1, at(bent_mask));
            }
            if (look->mirrored) {
                place(v, 1, at(bent_seen));
                place(v, 2, at(bent_share));
            }
            place(v, bent_map, at(0));
            v.color = cut(registers.diffuse(lane));
            if (state.fog) {
                v.specular[3] = registers.fog(lane);
            }
        });
    count_untranslated_of(state, read);
    seal();
    draw_placed(state, std::move(vertices), std::move(strip.elements));
    return true;
}

// The share of a color that a fog lets through from this distance.
static float clearness(const Fog &fog, float distance)
{
    const float thick = distance * fog.density;
    switch (fog.mode) {
    case D3DFOG_LINEAR:
        return std::clamp((fog.end - distance) / (fog.end - fog.start), 0.F,
                          1.F);
    case D3DFOG_EXP:
        return std::exp(-thick);
    default:
        return std::exp(-thick * thick);
    }
}

// A program that gives each vertex its colors and a place on the first image,
// and on the second if there is one. The combiners are the ones of a draw
// without a program.
bool SourceFrame::draw_program(const VertexProgram &program,
                               std::span<const uint16_t> indices)
{
    State state;
    raster(state);
    // The programs give the fog a distance of their own, or leave it at 0. It
    // is the same at every vertex, and each brings the share that shows there.
    const auto fog = std::exchange(state.fog, {});
    std::optional<float> distance;
    const unsigned read = plan_material(state, 0);
    constexpr unsigned second = 1;
    for (unsigned i = 0; i < state.stage_count; ++i) {
        if (!(read & (1U << i))) {
            continue;
        }
        if (i > second || (i == second && !program.sets_coordinates(i))) {
            unsupported("second image of a vertex program", i);
        }
        auto *image = D3D__pDevice->textures[i];
        if (!has_image(*image)) {
            if (shows_mirror(image)) {
                unsupported("image of a mirror", i);
            }
            if (image == screen_buffers[0].texture ||
                image == screen_buffers[1].texture) {
                unsupported("image of the screen in the world", i);
            }
            (void)draw_resource(image);
        }
    }
    const bool shiny = D3D__RenderState[D3DRS_SPECULARENABLE];
    Strip strip(indices);
    auto vertices = run_program(
        program, {strip.data, strip.stride, strip.count, strip.offsets},
        [&](frame::Vertex &v, const VertexProgram::Registers &registers,
            unsigned lane) {
            if (fog) {
                const float away = program.sets_fog() ? registers.fog(lane) : 0;
                if (distance.value_or(away) != away) {
                    unsupported("fog of a vertex program", 0);
                }
                distance = away;
            }
            const auto at = registers.coordinates(lane);
            place(v, 0, {at[0], at[1]});
            v.extra_uv = {at[0], at[1], 0, at[3]};
            state.divided |= at[3] != 1;
            if (read & (1U << second)) {
                const auto next = registers.coordinates(lane, second);
                if (next[3] != 1) {
                    unsupported("projected coordinates of a program", second);
                }
                place(v, second, {next[0], next[1]});
            }
            v.color = cut(registers.diffuse(lane));
            if (shiny) {
                v.specular = cut(registers.specular(lane));
            }
        });
    if (distance) {
        const float clear = clearness(*fog, *distance);
        if (clear < 1) {
            state.fog = Fog{fog->color, D3DFOG_NONE, 0, 0, 0};
            for (auto &v : vertices) {
                v.specular[3] = clear;
            }
        }
    }
    bind_material(images_, state, 0, read, [this](const D3DResource &texture) {
        return resolve_image(texture);
    });
    count_untranslated(state);
    seal();
    draw_placed(state, std::move(vertices), std::move(strip.elements));
    return true;
}

// MATERIAL_HOOK_BUMP adds a third image to the first, at a place that the
// slopes of the second move. Every such draw has the combiners of
// bump_pixel_shader_create and the numbers of material_bump_begin. The renderer
// knows both.
static bool bumps()
{
    const auto &device = *D3D__pDevice;
    const auto *slopes = static_cast<const D3DTexture *>(device.textures[1]);
    return device.pixel_shader && device.pixel_shader == bump_pixel_shader &&
           device.textures[0] && slopes && device.textures[2] &&
           (slopes->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT ==
               D3DFMT_R6G5B5;
}

void SourceFrame::draw(frame::Builder &into, std::span<const uint16_t> indices)
{
    Strip strip(indices);
    draw(into, {strip.data, strip.stride, strip.count, strip.offsets},
         std::move(strip.elements));
}

void SourceFrame::draw(frame::Builder &into, const Vertices &from,
                       std::vector<uint32_t> elements, Primitive primitive)
{
    const bool colored = !pass_ || &into != &pass_->builder;
    auto &device = *D3D__pDevice;
    if (device.vertex_shader != &fvf_vertex_shader) {
        unsupported("vertex program", device.vertex_shader_address);
    }
    const auto stride = from.stride;
    Attribute xyz(VERTEX_INPUT_POSITION, VERTEX_FORMAT_FLOATS(3), 12, stride,
                  true);
    const Weights weights(stride);
    const unsigned bones = weights.bones();
    Attribute normal(VERTEX_INPUT_NORMAL, VERTEX_FORMAT_FLOATS(3), 12, stride);
    Attribute diffuse(VERTEX_INPUT_DIFFUSE, D3DVSDT_D3DCOLOR, 4, stride);
    Attribute specular(VERTEX_INPUT_SPECULAR, D3DVSDT_D3DCOLOR, 4, stride);
    check_blend(bones);
    const auto &t = device.transforms;
    auto *world = t + D3DTS_WORLD;
    State state;
    state.view_projection = lens(into);
    if (bones == 1) {
        state.world = matrix(*world);
    }
    std::optional<VertexLight> light;
    if (colored && writes_nothing()) {
        coverage(state);
        cut_out(state);
        if (&into == &picture_ && !tests_.empty() && !tests_.back().report) {
            const auto counter = tests_.back().counter;
            state.counter = counter ? counter : counters_ + 1;
        }
        if (state.alpha_test) {
            state.factor = color(D3D__RenderState[D3DRS_TEXTUREFACTOR]);
            material(state, into);
            light.emplace();
        }
    } else if (colored) {
        raster(state);
        if (bumps()) {
            state.bump = true;
            for (; state.stage_count < 3; ++state.stage_count) {
                image(state, state.stage_count, state.stage_count);
            }
        } else {
            material(state, into);
        }
        light.emplace();
    } else {
        coverage(state);
        depth_alone();
    }
    state.primitive = primitive;
    count_untranslated(state);
    bool reads_normals = light && light->reads_normals();
    std::array<std::optional<Coordinates>, D3DTSS_MAXSTAGES> coordinates;
    for (unsigned i = 0; i < coordinates.size(); ++i) {
        if (reads_image(state, i)) {
            coordinates[i].emplace(i, stride);
            if (const auto projector = coordinates[i]->projector()) {
                state.projector = projector;
            }
            reads_normals |= coordinates[i]->reads_normals();
        }
    }
    std::optional<EyeNormals> normals;
    Vec last_normal{0, 0, 1};
    if (reads_normals) {
        normals.emplace(bones);
        if (!normal) {
            last_normal = kept_normal();
        }
    }
    std::vector<Clip> biased; // where a strip with a depth bias goes
    std::vector<frame::Vertex> vertices(from.count);
    for (size_t index = 0; index < vertices.size(); ++index) {
        auto &v = vertices[index];
        const auto *data = from.at(index);
        auto p = xyz.load<Vec>(data);
        auto n = normal ? normal.load<Vec>(data) : last_normal;
        const auto shares = weights.load(data);
        const auto facing = normals ? normals->turn(n, shares) : Vec{};
        const auto placed = skin(p, 1, shares, bones, world);
        const auto eye = transform(placed, t[D3DTS_VIEW], 1);
        if (state.depth_offset.steps != 0) {
            const auto *m = state.view_projection.data();
            auto &at = biased.emplace_back();
            for (unsigned i = 0; i < at.size(); ++i) {
                at[i] = placed[0] * m[i] + placed[1] * m[4 + i] +
                        placed[2] * m[8 + i] + m[12 + i];
            }
        }
        // Metal places the vertices of a model that has one matrix.
        if (bones > 1) {
            p = placed;
            n = skin(n, 0, shares, bones, world);
        }
        v.x = p[0];
        v.y = p[1];
        v.z = p[2];
        v.nx = n[0];
        v.ny = n[1];
        v.nz = n[2];
        if (light) {
            // The SDK gives vertices without colors a white and a black one.
            const VertexColors colors{
                color(diffuse ? diffuse.load<unsigned>(data) : 0xffffffff),
                color(specular ? specular.load<unsigned>(data) : 0)};
            const auto lit = light->shade(eye, facing, colors);
            v.color = lit.diffuse;
            v.specular = lit.specular;
        }
        for (unsigned i = 0; i < coordinates.size(); ++i) {
            if (coordinates[i]) {
                place(v, i, coordinates[i]->load(data, eye, facing));
            }
        }
    }
    if (state.depth_offset.steps != 0 &&
        bias_falls_short(biased, elements, primitive)) {
        note("D3DRS_ZBIAS", D3D__RenderState[D3DRS_ZBIAS], true);
    }
    into.draw_mesh(state, std::make_shared<const MeshData>(
                              std::move(vertices), std::move(elements)));
    if (state.counter && !tests_.back().counter) {
        tests_.back().counter = ++counters_;
    }
}

namespace
{
// The end from which on a line is in front of the camera.
Placed cut(const Placed &behind, const Placed &ahead)
{
    const float t = behind.at[2] / (behind.at[2] - ahead.at[2]);
    auto mix = [t](auto &from, const auto &to) {
        for (size_t i = 0; i < from.size(); ++i) {
            from[i] += t * (to[i] - from[i]);
        }
    };
    auto end = behind;
    mix(end.at, ahead.at);
    mix(end.colors.diffuse, ahead.colors.diffuse);
    mix(end.colors.specular, ahead.colors.specular);
    return end;
}

frame::Vertex moved(const Placed &from, float across, float down)
{
    const auto &at = from.at;
    frame::Vertex v{at[0] + across * at[3], at[1] + down * at[3], at[2]};
    v.rhw = at[3];
    v.color = from.colors.diffuse;
    v.specular = from.colors.specular;
    return v;
}
} // namespace

std::vector<Placed> SourceFrame::Vertices::placed(const Builder &into) const
{
    Attribute xyz(VERTEX_INPUT_POSITION, VERTEX_FORMAT_FLOATS(3), 12, stride,
                  true);
    Attribute diffuse(VERTEX_INPUT_DIFFUSE, D3DVSDT_D3DCOLOR, 4, stride);
    Attribute specular(VERTEX_INPUT_SPECULAR, D3DVSDT_D3DCOLOR, 4, stride);
    const auto *t = D3D__pDevice->transforms;
    const auto *world = t + D3DTS_WORLD;
    check_blend(1);
    const VertexLight light;
    if (light.reads_normals()) {
        unsupported("light on vertices without normals", stride);
    }
    const auto to_clip = lens(into);
    std::vector<Placed> all(count);
    const auto *bytes = data;
    for (auto &v : all) {
        const auto place = transform(xyz.load<Vec>(bytes), *world, 1);
        for (unsigned i = 0; i < v.at.size(); ++i) {
            v.at[i] = place[0] * to_clip[i] + place[1] * to_clip[4 + i] +
                      place[2] * to_clip[8 + i] + to_clip[12 + i];
        }
        const auto eye = transform(place, t[D3DTS_VIEW], 1);
        v.away = std::hypot(eye[0], eye[1], eye[2]);
        v.colors = light.shade(
            eye, {},
            {color(diffuse ? diffuse.load<unsigned>(bytes) : 0xffffffff),
             color(specular ? specular.load<unsigned>(bytes) : 0)});
        bytes += stride;
    }
    return all;
}

bool SourceFrame::shape(unsigned type, std::span<const std::byte> data,
                        unsigned stride)
{
    const Vertices from{reinterpret_cast<const unsigned char *>(data.data()),
                        stride, data.size() / stride};
    return attempt([&] { return draw_shape(picture_, type, from); });
}

bool SourceFrame::draw_shape(Builder &into, unsigned type, const Vertices &from)
{
    if (D3D__pDevice->pixel_shader) {
        const auto look = bent_look();
        if (type != D3DPT_TRIANGLESTRIP || !look || !look->blue) {
            unsupported("pixel shader", type);
        }
        return draw_ripple(into, *look, from);
    }
    switch (type) {
    case D3DPT_LINELIST:
    case D3DPT_LINESTRIP:
        return draw_lines(into, from, type == D3DPT_LINESTRIP);
    case D3DPT_QUADLIST: {
        if (!from.count) {
            return false;
        }
        if (from.count % 4 || from.count > UINT32_MAX) {
            unsupported("quad list vertex count", unsigned(from.count));
        }
        // spark_quads_draw supplies each perimeter separately. Join opposite
        // corners inside each quad without connecting neighboring sparks.
        std::vector<uint32_t> elements;
        elements.reserve(from.count / 4 * 6);
        for (uint32_t i = 0; i < from.count; i += 4) {
            elements.insert(elements.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
        }
        seal();
        draw(into, from, std::move(elements), Primitive::triangles);
        return true;
    }
    case D3DPT_TRIANGLESTRIP:
        return draw_strip(into, from);
    case D3DPT_POINTLIST:
        return draw_sprites(into, from);
    default:
        unsupported("vertices without indices", type);
    }
}

bool SourceFrame::draw_strip(Builder &into, const Vertices &from)
{
    // The chip draws nothing for less than a triangle.
    if (from.count < 3) {
        return false;
    }
    std::vector<uint32_t> elements(from.count);
    std::iota(elements.begin(), elements.end(), 0U);
    seal();
    draw(into, from, std::move(elements));
    return true;
}

// The strip of ripple_draw in src/screen/ripple.cpp, the only plain vertices of
// the game with a pixel shader that the picture knows. Its combiners take
// neither a fog nor a second color.
bool SourceFrame::draw_ripple(Builder &into, const BentLook &look,
                              const Vertices &from)
{
    if (&into != &picture_) {
        unsupported("shader over a copy of the screen",
                    D3D__pDevice->vertex_shader_handle);
    }
    if (from.count < 3) {
        return false;
    }
    for (const unsigned stage : {0U, look.image}) {
        const auto index = D3D__TextureState[stage][D3DTSS_TEXCOORDINDEX];
        if (index & texcoord_generation) {
            unsupported("generated texture coordinates", index);
        }
    }
    State state;
    coverage(state);
    output(state);
    const unsigned read = bend(state, look);
    const Coordinates shown(look.image, from.stride), map(0, from.stride);
    std::vector<frame::Vertex> vertices;
    for (const auto &corner : from.placed(into)) {
        const auto *data = from.at(vertices.size());
        auto &v = vertices.emplace_back(moved(corner, 0, 0));
        v.color[3] = v.color[2];
        v.specular = {};
        place(v, 0, shown.load(data, {}, {}));
        place(v, bent_map, map.load(data, {}, {}));
    }
    std::vector<uint32_t> elements(vertices.size());
    std::iota(elements.begin(), elements.end(), 0U);
    count_untranslated_of(state, read);
    seal();
    draw_placed(state, std::move(vertices), std::move(elements));
    return true;
}

// D3DDevice_SetRenderState_LineWidth in sdk/d3d8/state/line_width.cpp gives the
// chip a width in eighths of a pixel. The SDK does not say which pixels that
// takes. This is OpenGL's rule for lines without smooth edges. A line has its
// width in each column where it runs more across than down, and in each row
// where it does not, and no less than one pixel.
static float line_width()
{
    return std::fmax(line_width_scaled(D3D__RenderState[D3DRS_LINEWIDTH],
                                       D3D__pDevice->line_scale) /
                         LINE_WIDTH_SCALE,
                     1.0F);
}

// From the middle of such a line to one of its long sides, in pixels.
static Pair line_side(float across, float down, float pixels)
{
    const bool level = std::fabs(across) >= std::fabs(down);
    return level ? Pair{0, pixels / 2} : Pair{pixels / 2, 0};
}

// Smooth edges are OpenGL's rule too. The alpha of a pixel counts by how much
// of the pixel lies under a band as wide as the line. This is exact for a line
// that is level or upright. The ends stay sharp.
bool SourceFrame::draw_lines(Builder &into, const Vertices &from, bool strip)
{
    const auto &r = D3D__RenderState;
    const bool smooth = r[D3DRS_EDGEANTIALIAS];
    if (smooth && (!r[D3DRS_ALPHABLENDENABLE] ||
                   r[D3DRS_SRCBLEND] != D3DBLEND_SRCALPHA)) {
        unsupported("lines with smooth edges", r[D3DRS_SRCBLEND]);
    }
    State state;
    raster(state);
    images_.material(state);
    if (state.texture || state.layers[0]) {
        unsupported("lines with an image", state.stage_count);
    }
    // A line has no sides, and the chip offsets only the depth of polygons.
    state.primitive = Primitive::triangles;
    state.cull = Cull::none;
    state.depth_offset = {};
    const float pixels = line_width();
    const float width = float(into.width());
    const float height = float(into.height());
    const auto placed = from.placed(into);
    std::vector<frame::Vertex> vertices;
    std::vector<uint32_t> elements;
    for (size_t i = 1; i < placed.size(); i += strip ? 1 : 2) {
        auto a = placed[i - 1], b = placed[i];
        if (a.at[2] < 0 && b.at[2] < 0) {
            continue;
        }
        if (a.at[2] < 0) {
            a = cut(a, b);
        } else if (b.at[2] < 0) {
            b = cut(b, a);
        }
        if (a.at[3] <= 0 || b.at[3] <= 0) {
            continue;
        }
        const float across = (b.at[0] / b.at[3] - a.at[0] / a.at[3]) * width;
        const float down = (b.at[1] / b.at[3] - a.at[1] / a.at[3]) * height;
        const float length = std::hypot(across, down);
        if (smooth && length > 0) {
            // From the middle to where a pixel is no longer all under the band,
            // and to where none of it is.
            const float x = -down / length / width,
                        y = across / length / height;
            const auto first = uint32_t(vertices.size());
            for (const auto &[by, share] :
                 {std::pair{-pixels - 1, 0.F}, std::pair{1 - pixels, 1.F},
                  std::pair{pixels - 1, 1.F}, std::pair{pixels + 1, 0.F}}) {
                for (const auto *end : {&a, &b}) {
                    vertices.push_back(moved(*end, by * x, by * y));
                    vertices.back().color[3] *= share;
                }
            }
            for (const auto band : {0, 2, 4}) {
                for (const auto n : {0, 1, 2, 2, 1, 3}) {
                    elements.push_back(first + band + n);
                }
            }
            continue;
        }
        // The target is two wide and two high here.
        const auto side = line_side(across, down, pixels);
        const float x = 2 * side[0] / width, y = 2 * side[1] / height;
        const auto first = uint32_t(vertices.size());
        vertices.insert(vertices.end(), {moved(a, -x, -y), moved(a, x, y),
                                         moved(b, -x, -y), moved(b, x, y)});
        for (const auto n : {0, 1, 2, 2, 1, 3}) {
            elements.push_back(first + n);
        }
    }
    if (elements.empty()) {
        return false;
    }
    count_untranslated_of(state, 0, smooth);
    seal();
    into.draw(state, vertices, elements);
    return true;
}

namespace
{
// The width of a point in pixels, by its distance from the eye. The words that
// point_states_send in sdk/d3d8/send/states.cpp gives the chip come to
// Direct3D's own formula, cut to the least and the greatest size.
class PointSize
{
  public:
    PointSize()
        : least_(state(D3DRS_POINTSIZE_MIN)), most_(state(D3DRS_POINTSIZE_MAX)),
          size_(state(D3DRS_POINTSIZE)),
          scaled_(D3D__RenderState[D3DRS_POINTSCALEENABLE])
    {
        // The chip divides by the range.
        if (scaled_ && !(most_ > least_)) {
            unsupported("points of one size", float_bits(most_));
        }
        size_ *= scaled_ ? float(D3D__pDevice->viewport.Height)
                         : D3D__pDevice->line_scale;
    }
    float at(float away) const
    {
        float size = size_;
        if (scaled_) {
            size /= std::sqrt(state(D3DRS_POINTSCALE_A) +
                              state(D3DRS_POINTSCALE_B) * away +
                              state(D3DRS_POINTSCALE_C) * away * away);
        }
        return std::fmin(std::fmax(size, least_), most_);
    }

  private:
    static float state(unsigned which)
    {
        return bits_float(D3D__RenderState[which]);
    }
    float least_, most_, size_;
    bool scaled_;
};
} // namespace

// Each point is a square on the target that shows all of an image. The SDK sets
// up the chip to begin with the stage that has the image, as combiners_send in
// sdk/d3d8/send/combiners.cpp shows.
bool SourceFrame::draw_sprites(Builder &into, const Vertices &from)
{
    if (!D3D__RenderState[D3DRS_POINTSPRITEENABLE]) {
        unsupported("points that are no sprites", unsigned(from.count));
    }
    const auto &s = D3D__TextureState[POINT_SPRITE_STAGE];
    if (s[D3DTSS_TEXTURETRANSFORMFLAGS] != D3DTTFF_DISABLE) {
        unsupported("moved image of a sprite", s[D3DTSS_TEXTURETRANSFORMFLAGS]);
    }
    State state;
    raster(state);
    material(state, into, POINT_SPRITE_STAGE);
    // A point has no sides, and the chip offsets only the depth of polygons.
    state.primitive = Primitive::triangles;
    state.cull = Cull::none;
    state.depth_offset = {};
    constexpr std::array<Pair, 4> corners{{{0, 0}, {1, 0}, {0, 1}, {1, 1}}};
    const PointSize size;
    std::vector<frame::Vertex> vertices;
    std::vector<uint32_t> elements;
    for (const auto &point : from.placed(into)) {
        const float pixels = size.at(point.away);
        const float x = pixels / float(into.width());
        const float y = pixels / float(into.height());
        const auto first = uint32_t(vertices.size());
        for (const auto &[u, v] : corners) {
            auto &corner = vertices.emplace_back(
                moved(point, (2 * u - 1) * x, (1 - 2 * v) * y));
            corner.u = u;
            corner.v = v;
        }
        for (const auto n : {0, 1, 2, 2, 1, 3}) {
            elements.push_back(first + n);
        }
    }
    count_untranslated(state, POINT_SPRITE_STAGE);
    seal();
    into.draw(state, vertices, elements);
    return true;
}

// Whether the first stage takes the first coordinates of its vertices as they
// are. The game leaves the source of the coordinates and the transform as the
// last model had them. The chip runs vertices that are placed on the screen
// through a program that neither moves nor makes coordinates, and
// sdk/d3d8/state/texcoord_index.cpp then has the stage read its own set.
static bool reads_first_set(const unsigned *s)
{
    const auto index = s[D3DTSS_TEXCOORDINDEX];
    const bool made = index & texcoord_generation;
    const bool placed =
        D3D__pDevice->vertex_shader->flags & VERTEX_SHADER_PRETRANSFORMED;
    return placed ? !index || made : !index && !s[D3DTSS_TEXTURETRANSFORMFLAGS];
}

void SourceFrame::movie()
{
    auto &device = *D3D__pDevice;
    auto &tex = movie_textures[movie_texture_index];
    const auto &s = D3D__TextureState[0];
    if (device.textures[0] != &tex ||
        device.render_target != device.buffers[0] || device.pixel_shader ||
        device.vertex_shader != &fvf_vertex_shader ||
        device.vertex_shader_handle != (D3DFVF_XYZRHW | D3DFVF_TEX1) ||
        D3D__TextureState[1][D3DTSS_COLOROP] != D3DTOP_DISABLE ||
        !reads_first_set(s)) {
        unsupported("movie state", device.vertex_shader_handle);
    }
    unsigned data, pitch, slice, format, size;
    texture_level_layout(&tex, 0, 0, &data, &pitch, &slice, &format, &size);
    if ((data & ~PHYSICAL_MAP) || pitch != MOVIE_WIDTH * 4 ||
        slice != pitch * MOVIE_HEIGHT ||
        ((format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT) !=
            D3DFMT_LIN_A8R8G8B8) {
        unsupported("movie layout", format);
    }
    check_movie_surfaces(movie_texture_bases[0], movie_texture_bases[1], slice);
    const auto *base = reinterpret_cast<const std::byte *>(
        movie_texture_bases[movie_texture_index]);
    static_assert(sizeof(tex) == 20);
    content::XprResource page{
        content::ResourceKind::texture,
        {std::as_bytes(std::span{&tex, 1}), "movie texture"},
        {{base, slice}, "movie pixels"}};
    frame::State state;
    raster(state);
    state.screen = true;
    state.stage_count = 1;
    sample(state, 0);
    state.stages[0].rgb = channel(s, D3DTSS_COLOROP, true, true);
    state.stages[0].alpha = channel(s, D3DTSS_ALPHAOP, true, true);
    state.texture = images_.resolve(page);
    if (state.texture->width != MOVIE_WIDTH ||
        state.texture->height != MOVIE_HEIGHT) {
        unsupported("movie dimensions", size);
    }
    count_untranslated(state);
    const auto offset = screen_offset();
    std::array<frame::Vertex, 4> vertices{};
    for (unsigned i = 0; i < vertices.size(); ++i) {
        const auto &source = movie_quad[i];
        const auto &p = source.position;
        auto &v = vertices[i];
        v.x = chip_position(p.x + offset[0]);
        v.y = chip_position(p.y + offset[1]);
        v.z = p.z;
        v.rhw = p.w;
        // Linear Xbox textures use texels. Metal samples normalized UVs.
        v.u = source.u / state.texture->width;
        v.v = source.v / state.texture->height;
    }
    picture_.draw(state, vertices);
}

namespace
{
// What a later stage makes of one channel, if it passes the channel on or
// multiplies it by the texture factor.
std::optional<Combine> later_stage(unsigned stage, unsigned op)
{
    const auto &s = D3D__TextureState[stage];
    try {
        const auto result =
            channel(s, op, false, D3D__pDevice->textures[stage]);
        if (result == Combine::current || result == Combine::current_2x ||
            result == Combine::current_4x ||
            result == Combine::modulate_factor) {
            return result;
        }
    } catch (const Unsupported &) {
        // The screen path reports the unsupported layout as a whole.
    }
    return {};
}

// The first stage of a quad with an image, and any later ones, which the game
// leaves on from the draw before. Returns false if the state asks for more.
bool one_stage(State &state)
{
    const auto &s = D3D__TextureState[0];
    if (!reads_first_set(s)) {
        return false;
    }
    state.stage_count = 1;
    sample(state, 0);
    state.stages[0].rgb = channel(s, D3DTSS_COLOROP, true, true);
    state.stages[0].alpha = channel(s, D3DTSS_ALPHAOP, true, true);
    for (unsigned i = 1; i < D3DTSS_MAXSTAGES; ++i) {
        if (D3D__TextureState[i][D3DTSS_COLOROP] == D3DTOP_DISABLE) {
            break;
        }
        const auto rgb = later_stage(i, D3DTSS_COLOROP);
        const auto alpha = later_stage(i, D3DTSS_ALPHAOP);
        if (!rgb || !alpha) {
            return false;
        }
        auto &stage = state.stages[state.stage_count++];
        stage.rgb = *rgb;
        stage.alpha = *alpha;
    }
    return true;
}

// What a filter's pixel shader makes of its image. Returns false for any other
// pixel shader. src/screen/filter.cpp sets up the combiners of these two, and
// their constants are in the state of each draw.
bool filter(State &state)
{
    const auto &r = D3D__RenderState;
    const auto *shader = D3D__pDevice->pixel_shader;
    if (shader && shader == screen_filter_shade_shader) {
        sample(state, 0);
        state.screen_filter.emplace(ScreenFilter::Kind::lift,
                                    color(r[D3DRS_PSCONSTANT0_0]));
        return true;
    }
    if (!shader || shader != screen_filter_taps_shader) {
        return false;
    }
    std::array<float, 4> weights{};
    for (unsigned i = 0; i < weights.size(); ++i) {
        sample(state, i);
        // The first two combiners take two samples each. The input that names
        // a weight has its sign.
        const bool second = i & 1;
        const auto inputs = r[D3DRS_PSRGBINPUTS0 + i / 2];
        const auto input = inputs >> (second ? 8 : 24) & 0xff;
        const auto weight =
            r[(second ? D3DRS_PSCONSTANT1_0 : D3DRS_PSCONSTANT0_0) + i / 2];
        const unsigned from = second ? PS_REGISTER_C1 : PS_REGISTER_C0;
        if (input == (from | PS_INPUTMAPPING_SIGNED_IDENTITY)) {
            weights[i] = color(weight)[0];
        } else if (input == (from | PS_INPUTMAPPING_SIGNED_NEGATE)) {
            weights[i] = -color(weight)[0];
        } else if (input) {
            unsupported("weight of a screen filter", input);
        }
    }
    state.screen_filter.emplace(ScreenFilter::Kind::taps, weights);
    return true;
}

// Whether a texture has the shape of a buffer of the screen. The Data of a
// model's texture counts from the start of a file and can equal a buffer's.
bool lies_over_screen(const D3DResource &resource, const Builder &picture)
{
    if ((resource.Common & D3DCOMMON_TYPE_MASK) != D3DCOMMON_TYPE_TEXTURE) {
        return false;
    }
    const auto &texture = static_cast<const D3DTexture &>(resource);
    return texture.Size && texture_width(texture) == picture.width() &&
           texture_height(texture) == picture.height();
}

// Whether four corners replace every pixel of a target of this size.
bool covers(const State &state, std::span<const std::byte> data,
            unsigned stride, const Builder &target)
{
    if (state.blend != Blend::opaque || state.alpha_test || state.depth_test ||
        state.stencil != Stencil::keep || state.cull != Cull::none) {
        return false;
    }
    Attribute position(VERTEX_INPUT_POSITION, VERTEX_FORMAT_FLOATS(4), 16,
                       stride, true);
    const auto offset = screen_offset();
    std::array<std::array<float, 4>, 4> at;
    for (unsigned i = 0; i < at.size(); ++i) {
        at[i] = position.load<std::array<float, 4>>(
            reinterpret_cast<const unsigned char *>(data.data()) + i * stride);
        at[i][0] = chip_position(at[i][0] + offset[0]);
        at[i][1] = chip_position(at[i][1] + offset[1]);
    }
    return at[0][0] <= 0 && at[2][0] == at[0][0] && at[0][1] <= 0 &&
           at[1][1] == at[0][1] && at[3][0] >= float(target.width()) &&
           at[1][0] == at[3][0] && at[3][1] >= float(target.height()) &&
           at[2][1] == at[3][1];
}
} // namespace

void SourceFrame::lose(const D3DResource &texture)
{
    images_.screens.lose(texture);
    held_.erase(&texture);
}

bool SourceFrame::has_image(const D3DResource &texture) const
{
    return held_.contains(&texture) || images_.screens.contents(texture) ||
           images_.screens.image(texture) ||
           (buffer_ && texture.Data == *buffer_ &&
            lies_over_screen(texture, picture_));
}

uint32_t SourceFrame::resolve_image(const D3DResource &texture)
{
    if (const auto found = held_.find(&texture); found != held_.end()) {
        auto &held = found->second;
        if (held.builder) {
            auto drawn = std::make_shared<const Frame>(held.builder->finish());
            held.builder.reset();
            held.image = picture_.image(drawn);
            if (held.mirror) {
                held.seen = std::move(drawn);
            }
        }
        return held.image;
    }
    if (const auto kept = images_.screens.contents(texture)) {
        auto &image = screen_images_[kept];
        if (!image) {
            image = picture_.image(kept);
        }
        return image;
    }
    if (const auto kept = images_.screens.image(texture)) {
        auto &image = kept_images_[kept];
        if (!image) {
            image = picture_.kept(kept);
        }
        return image;
    }
    if (buffer_ && texture.Data == *buffer_ &&
        lies_over_screen(texture, picture_)) {
        return picture_.snapshot();
    }
    return 0;
}

Builder *SourceFrame::held_target(const D3DTexture &texture, bool covered)
{
    const auto found = held_.find(&texture);
    if (found != held_.end() && found->second.builder) {
        return &*found->second.builder;
    }
    Builder begun(texture_width(texture), texture_height(texture));
    if (!covered) {
        const auto under = images_.screens.contents(texture);
        if (under && under->draws().empty()) {
            begun.clear(under->clear());
        } else {
            return nullptr;
        }
    }
    lose(texture);
    return &held_[&texture].builder.emplace(std::move(begun));
}

bool SourceFrame::screen_quad(std::span<const std::byte> data, unsigned stride)
{
    auto &device = *D3D__pDevice;
    // The game's fades give only a color to each corner.
    constexpr unsigned long colors = D3DFVF_XYZRHW | D3DFVF_DIFFUSE;
    const auto format = device.vertex_shader_handle;
    auto *texture = device.textures[0];
    const auto page = bank_resource(texture);
    if (texture && !page && device.pixel_shader) {
        note("pixel shader", D3D__RenderState[D3DRS_PSTEXTUREMODES]);
        return false;
    }
    if (format == (D3DFVF_XYZRHW | D3DFVF_TEX3)) {
        return attempt([&] { return dock_quad(data, stride); });
    }
    // The game gives the images that it has drawn no color at the corners.
    const auto plain = D3DFVF_XYZRHW | D3DFVF_TEX1;
    if (format == plain ? !texture || page : texture && format == colors) {
        return false;
    }
    const auto held = texture && !page ? resolve_image(*texture) : 0;
    if (texture && !page && !held) {
        return false;
    }
    if (device.vertex_shader != &fvf_vertex_shader || device.pixel_shader ||
        (format != colors && format != (colors | D3DFVF_TEX1) &&
         format != plain) ||
        data.size() != size_t(stride) * 4) {
        unsupported("image bank vertex layout", stride);
    }
    frame::State state;
    raster(state);
    state.screen = true;
    if (!texture) {
        // Stage zero passes on the four colors.
        images_.material(state);
    } else if (!one_stage(state)) {
        if (held) {
            note("texture stages of a copy of the screen", format);
            return false;
        }
        unsupported("image bank sampler", D3D__TextureState[0][D3DTSS_COLOROP]);
    } else if (held) {
        state.snapshot = held;
    } else {
        std::span<const std::byte> entries;
        // A palette stays bound after its image is gone. Only a texture of
        // palette indices reads it.
        const auto code = (page->header.u32(12) & D3DFORMAT_FORMAT_MASK) >>
                          D3DFORMAT_FORMAT_SHIFT;
        if (code == D3DFMT_P8) {
            auto palette = bank_resource(device.palettes[0]);
            if (!palette || palette->kind != content::ResourceKind::palette) {
                throw std::runtime_error("image bank palette not resident");
            }
            entries = palette->data.bytes();
        }
        state.texture = images_.resolve(*page, entries);
    }
    return draw_quad(picture_, state, data, stride);
}

bool SourceFrame::screen_lines(std::span<const std::byte> data, unsigned stride)
{
    return attempt([&] {
        if (D3D__pDevice->pixel_shader) {
            unsupported("pixel shader", stride);
        }
        State state;
        raster(state);
        state.screen = true;
        images_.material(state);
        if (state.texture || state.layers[0]) {
            unsupported("lines with an image", state.stage_count);
        }
        state.primitive = Primitive::triangles;
        state.cull = Cull::none;
        state.depth_offset = {};
        Attribute position(VERTEX_INPUT_POSITION, VERTEX_FORMAT_FLOATS(4), 16,
                           stride, true);
        Attribute diffuse(VERTEX_INPUT_DIFFUSE, D3DVSDT_D3DCOLOR, 4, stride,
                          true);
        const auto offset = screen_offset();
        const auto *bytes =
            reinterpret_cast<const unsigned char *>(data.data());
        std::vector<frame::Vertex> ends(data.size() / stride);
        for (auto &v : ends) {
            const auto p = position.load<Clip>(bytes);
            v = {chip_position(p[0] + offset[0]),
                 chip_position(p[1] + offset[1]), p[2]};
            v.rhw = p[3];
            v.color = color(diffuse.load<unsigned>(bytes));
            bytes += stride;
        }
        std::vector<frame::Vertex> vertices;
        std::vector<uint32_t> elements;
        for (size_t i = 1; i < ends.size(); i += 2) {
            const auto &a = ends[i - 1], &b = ends[i];
            const auto side = line_side(b.x - a.x, b.y - a.y, line_width());
            const auto first = uint32_t(vertices.size());
            for (const auto *end : {&a, &b}) {
                for (const float way : {-1.F, 1.F}) {
                    auto &corner = vertices.emplace_back(*end);
                    corner.x += way * side[0];
                    corner.y += way * side[1];
                }
            }
            for (const auto n : {0, 1, 2, 2, 1, 3}) {
                elements.push_back(first + n);
            }
        }
        count_untranslated(state);
        picture_.draw(state, vertices, elements);
        return true;
    });
}

// Whether a dock's pass leaves the screen of each turn here for the next one.
static bool in_dock(const D3DResource &texture)
{
    return std::ranges::any_of(
        docks, [&](const Dock &dock) { return dock.pass.texture == &texture; });
}

// Under water dock_pass_scroll_draw lays the screen of the turn before over
// this one. The alpha comes from an image that moves.
bool SourceFrame::dock_quad(std::span<const std::byte> data, unsigned stride)
{
    if (D3D__pDevice->pixel_shader) {
        unsupported("pixel shader", stride);
    }
    State state;
    raster(state);
    state.screen = true;
    images_.material(state, 0, [this](const D3DResource &texture) {
        const auto image = resolve_image(texture);
        if (!image && in_dock(texture)) {
            unsupported("image of the screen in the world", 0);
        }
        return image;
    });
    return draw_quad(picture_, state, data, stride);
}

// Whether the pixel shader is cave_distortion_program. It takes the dot
// products of a texel with the coordinates of the next two stages for a place
// in the third image, and shows that.
static bool warps()
{
    constexpr unsigned dot_product = 0x11, dot_st = 9, from_minus_1 = 1;
    constexpr unsigned zero = PS_REGISTER_ZERO, alpha = PS_CHANNEL_ALPHA;
    constexpr unsigned sign = PS_INPUTMAPPING_SIGNED_IDENTITY;
    const auto &r = D3D__RenderState;
    return D3D__pDevice->pixel_shader &&
           r[D3DRS_PSTEXTUREMODES] == PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D,
                                                      dot_product, dot_st,
                                                      PS_TEXTUREMODES_NONE) &&
           r[D3DRS_PSDOTMAPPING] == (from_minus_1 | from_minus_1 << 4) &&
           !r[D3DRS_PSINPUTTEXTURE] &&
           r[D3DRS_PSRGBINPUTS0] ==
               PS_COMBINERINPUTS((PS_REGISTER_T0 + 2) | sign, PS_REGISTER_ONE,
                                 zero, zero) &&
           r[D3DRS_PSALPHAINPUTS0 + 1] ==
               PS_COMBINERINPUTS(PS_REGISTER_C0 | alpha | sign,
                                 PS_REGISTER_ONE | alpha, zero | alpha,
                                 zero | alpha) &&
           !r[D3DRS_PSFINALCOMBINERINPUTSABCD] &&
           !r[D3DRS_PSFINALCOMBINERINPUTSEFG];
}

// The screen as noise moves it, in a texture that a cave's haze then shows.
bool SourceFrame::warped_copy(const D3DTexture &texture,
                              std::span<const std::byte> data, unsigned stride)
{
    const auto *from =
        static_cast<const D3DTexture *>(D3D__pDevice->textures[2]);
    const auto screen = data.empty() || !from ? 0 : resolve_image(*from);
    if (!screen) {
        note("image of the screen in the world", from ? from->Data : 0);
        return false;
    }
    return attempt([&] {
        State state;
        raster(state);
        state.screen = true;
        image(state, 0, 0);
        sample(state, 1, 2);
        Attribute position(VERTEX_INPUT_POSITION, VERTEX_FORMAT_FLOATS(4), 16,
                           stride, true);
        Attribute noise(VERTEX_INPUT_TEXCOORD0, VERTEX_FORMAT_FLOATS(2), 8,
                        stride, true);
        Attribute across(VERTEX_INPUT_TEXCOORD0 + 1, VERTEX_FORMAT_FLOATS(3),
                         12, stride, true);
        Attribute down(VERTEX_INPUT_TEXCOORD0 + 2, VERTEX_FORMAT_FLOATS(3), 12,
                       stride, true);
        const float texels[]{float(texture_width(*from)),
                             float(texture_height(*from))};
        const auto *bytes =
            reinterpret_cast<const unsigned char *>(data.data());
        const Pair reach{across.load<Vec>(bytes)[0], down.load<Vec>(bytes)[1]};
        const auto offset = screen_offset();
        std::array<frame::Vertex, 4> vertices{};
        for (auto &v : vertices) {
            const auto p = position.load<Clip>(bytes);
            const auto u = across.load<Vec>(bytes), t = down.load<Vec>(bytes);
            if (u[0] != reach[0] || u[1] != 0 || t[0] != 0 ||
                t[1] != reach[1]) {
                unsupported("coordinates of a warp", 0);
            }
            v.x = chip_position(p[0] + offset[0]);
            v.y = chip_position(p[1] + offset[1]);
            v.z = p[2];
            v.rhw = p[3];
            place(v, 0, noise.load<Pair>(bytes));
            place(v, 1, {u[2] / texels[0], t[2] / texels[1]});
            v.color = white;
            bytes += stride;
        }
        constexpr unsigned read = 5; // the noise and the screen
        count_untranslated_of(state, read);
        state.screen_filter = {
            ScreenFilter::Kind::warp,
            {reach[0] / texels[0], reach[1] / texels[1], 0,
             color(D3D__RenderState[D3DRS_PSCONSTANT0_0 + 1])[3]}};
        // The game leaves the last column and row to the file's own texels.
        State under;
        under.screen = true;
        under.primitive = Primitive::strip;
        under.depth_test = under.depth_write = false;
        under.texture = images_.resolve(
            model_resource(D3D__pDevice->render_target->Parent));
        auto &into = *held_target(texture, true);
        std::array<frame::Vertex, 4> all{};
        for (unsigned i = 0; i < all.size(); ++i) {
            const float right = i & 1, low = i >> 1;
            all[i].x = right * float(into.width());
            all[i].y = low * float(into.height());
            all[i].u = right;
            all[i].v = low;
            all[i].rhw = 1;
            all[i].color = white;
        }
        into.draw(under, all);
        state.layer_snapshots[0] = into.outer(screen);
        into.draw(state, vertices);
        return true;
    });
}

bool SourceFrame::screen_copy(std::span<const std::byte> data, unsigned stride)
{
    const auto &device = *D3D__pDevice;
    const auto *texture =
        static_cast<const D3DTexture *>(device.render_target->Parent);
    if (!texture) {
        return false;
    }
    if (warps() ? warped_copy(*texture, data, stride)
                : texture_copy(*texture, data, stride)) {
        return true;
    }
    auto &screens = images_.screens;
    const auto under = screens.contents(*texture);
    lose(*texture);
    const auto *from = static_cast<const D3DTexture *>(device.textures[0]);
    if (data.empty() || !under || !from ||
        (texture != screen_buffers[0].texture &&
         texture != screen_buffers[1].texture)) {
        return false;
    }
    // The copy adds two frames around the picture. A chain of copies, each with
    // the one before in its picture, ends here.
    const auto picture = screens.drawn(from->Data);
    if (!picture || picture->nesting() + 2 > nesting_limit ||
        texture_width(*from) != picture->width() ||
        texture_height(*from) != picture->height() || !under->draws().empty()) {
        return false;
    }
    State state;
    raster(state);
    state.screen = true;
    if (!one_stage(state)) {
        return false;
    }
    Builder copy(under->width(), under->height());
    copy.clear(under->clear());
    state.snapshot = copy.image(picture);
    // The buffer is a linear texture, whose coordinates count texels.
    if (!draw_quad(copy, state, data, stride, 1.F / picture->width(),
                   1.F / picture->height())) {
        return false;
    }
    screens.fill(*texture, std::make_shared<const Frame>(copy.finish()));
    return true;
}

SourceFrame::HeldDraw SourceFrame::held_strip(std::span<const uint16_t> indices)
{
    const auto &device = *D3D__pDevice;
    const auto *texture = drawn_texture();
    const auto held = held_.find(texture);
    if (held == held_.end() || !held->second.builder) {
        // focus_shadow_part_draw in src/shadow/buffer.cpp draws on the screen
        // while the focus unit is hidden. In the opening nothing of it can be
        // seen there, behind the scenery and below the picture.
        note(texture ? "strip into a texture without a copy to join"
                     : "strip on the screen outside of its queue",
             texture ? texture->Data : 0);
        return {false, false};
    }
    if (device.vertex_shader != &fvf_vertex_shader || device.pixel_shader) {
        note("shader over a copy of the screen", device.vertex_shader_handle);
        return {false, held->second.mirror};
    }
    const bool joined = attempt([&] {
        draw(*held->second.builder, indices);
        return true;
    });
    return {joined, joined || held->second.mirror};
}

SourceFrame::HeldDraw SourceFrame::held_shape(unsigned type,
                                              std::span<const std::byte> data,
                                              unsigned stride)
{
    const auto held = held_.find(drawn_texture());
    if (held == held_.end() || !held->second.builder ||
        (D3D__pDevice->vertex_shader_handle & D3DFVF_POSITION_MASK) !=
            D3DFVF_XYZ) {
        return {false, false};
    }
    const auto &r = D3D__RenderState;
    if (held->second.mirror && !r[D3DRS_COLORWRITEENABLE] &&
        !r[D3DRS_ZWRITEENABLE]) {
        // mirror_plane_stencil_draw marks where the mirror's plane can be
        // seen. No draw of the game reads those marks.
        return {false, true};
    }
    const Vertices from{reinterpret_cast<const unsigned char *>(data.data()),
                        stride, data.size() / stride};
    // A shape without a triangle or a line to show takes nothing from the copy.
    bool joined = false;
    const bool valid = attempt([&] {
        joined = draw_shape(*held->second.builder, type, from);
        return true;
    });
    return {joined, valid || held->second.mirror};
}

bool SourceFrame::texture_copy(const D3DTexture &texture,
                               std::span<const std::byte> data, unsigned stride)
{
    const auto &device = *D3D__pDevice;
    const auto *from = static_cast<const D3DTexture *>(device.textures[0]);
    if (data.empty() || !from || from == &texture ||
        device.vertex_shader != &fvf_vertex_shader) {
        return false;
    }
    if (!has_image(*from)) {
        return false;
    }
    State state;
    raster(state);
    state.screen = true;
    if (device.pixel_shader ? !filter(state) : !one_stage(state)) {
        note(device.pixel_shader ? "pixel shader"
                                 : "texture stages of a copy of the screen",
             device.vertex_shader_handle);
        return false;
    }
    const bool taps = state.screen_filter &&
                      state.screen_filter->kind == ScreenFilter::Kind::taps;
    if (taps) {
        for (unsigned i = 1; i < D3DTSS_MAXSTAGES; ++i) {
            if (device.textures[i] != from &&
                state.screen_filter->numbers[i] != 0) {
                note("image of a screen filter tap", i);
                return false;
            }
        }
    }
    const Builder size(texture_width(texture), texture_height(texture));
    auto *into = held_target(texture, covers(state, data, stride, size));
    if (!into) {
        note("copy of the screen over a part of a texture", texture.Data);
        return false;
    }
    state.snapshot = into->outer(resolve_image(*from));
    if (taps) {
        for (unsigned i = 1; i < D3DTSS_MAXSTAGES; ++i) {
            if (device.textures[i] == from) {
                state.layer_snapshots[i - 1] = state.snapshot;
            }
        }
    }
    // Only the coordinates of a linear texture count its texels.
    const bool texels = from->Size;
    return draw_quad(*into, state, data, stride,
                     texels ? 1.F / float(texture_width(*from)) : 1,
                     texels ? 1.F / float(texture_height(*from)) : 1);
}

bool SourceFrame::draw_quad(frame::Builder &into, frame::State &state,
                            std::span<const std::byte> data, unsigned stride,
                            float across, float down)
{
    const bool placed = state.texture || state.snapshot;
    Attribute position(VERTEX_INPUT_POSITION, VERTEX_FORMAT_FLOATS(4), 16,
                       stride, true);
    Attribute diffuse(VERTEX_INPUT_DIFFUSE, D3DVSDT_D3DCOLOR, 4, stride);
    Attribute uv(VERTEX_INPUT_TEXCOORD0, VERTEX_FORMAT_FLOATS(2), 8, stride,
                 placed);
    auto *bytes = reinterpret_cast<const unsigned char *>(data.data());
    count_untranslated(state);
    const auto offset = screen_offset();
    std::array<frame::Vertex, 4> vertices{};
    for (auto &v : vertices) {
        auto p = position.load<std::array<float, 4>>(bytes);
        auto t = placed ? uv.load<std::array<float, 2>>(bytes)
                        : std::array<float, 2>{};
        v.x = chip_position(p[0] + offset[0]);
        v.y = chip_position(p[1] + offset[1]);
        v.z = p[2];
        v.rhw = p[3];
        v.u = t[0] * across;
        v.v = t[1] * down;
        for (unsigned i = 1; i < D3DTSS_MAXSTAGES; ++i) {
            if (state.layer_snapshots[i - 1]) {
                const Attribute more(VERTEX_INPUT_TEXCOORD0 + i,
                                     VERTEX_FORMAT_FLOATS(2), 8, stride, true);
                t = more.load<std::array<float, 2>>(bytes);
                place(v, i, {t[0] * across, t[1] * down});
            }
        }
        // The SDK gives vertices without colors a white one.
        v.color = color(diffuse ? diffuse.load<unsigned>(bytes) : 0xffffffff);
        bytes += stride;
    }
    return numbers_good([&] {
        into.draw(state, vertices);
        return true;
    });
}

bool SourceFrame::addition(State state, frame::Geometry mesh)
{
    auto *into = &picture_;
    if (const auto *texture = drawn_texture()) {
        const auto held = held_.find(texture);
        if (held == held_.end() || !held->second.builder) {
            return false;
        }
        into = &*held->second.builder;
    }
    add_screen_offset(state.view_projection, *into);
    return numbers_good([&] {
        into->draw_mesh(state, std::move(mesh));
        return true;
    });
}

std::shared_ptr<const frame::Frame> SourceFrame::finish()
{
    images_.end_frame();
    seal();
    // The back buffer has the same size either way. This setting tells the
    // television how wide to show it, and the game's camera how much to fit in.
    picture_.aspect(present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN
                        ? Aspect::wide
                        : Aspect::standard);
    // The chip loads the last ramp set before a swap as it shows that swap's
    // picture. The game gives all three colors the same one.
    const auto &gpu = D3D__pDevice->gpu;
    const auto &ramp = gpu.ramps[gpu.ramp];
    if (std::memcmp(ramp.red, ramp.green, sizeof(ramp.red)) ||
        std::memcmp(ramp.red, ramp.blue, sizeof(ramp.red))) {
        unsupported("gamma ramp of each color", gpu.ramp);
    }
    picture_.gamma(std::to_array(ramp.red));
    // The game goes on from these in the next turn.
    auto leave = [&](const D3DTexture *texture) {
        if (texture && held_.contains(texture)) {
            images_.screens.fill(*texture,
                                 picture_.keep(resolve_image(*texture)));
        }
    };
    for (const auto &buffer : screen_buffers) {
        leave(buffer.texture);
    }
    for (const auto &dock : docks) {
        leave(dock.pass.texture);
    }
    for (auto &[texture, held] : held_) {
        if (!held.mirror) {
            continue;
        }
        if (held.builder) {
            held.seen = std::make_shared<const Frame>(held.builder->finish());
            held.builder.reset();
        }
        images_.screens.fill(*texture, held.seen);
    }
    auto picture = std::make_shared<const Frame>(picture_.finish());
    if (buffer_) {
        images_.screens.drew(*buffer_, picture);
    }
    return picture;
}
} // namespace ngb
