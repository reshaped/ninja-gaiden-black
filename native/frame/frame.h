// resolved draws own their geometry and pin exact image contents
#ifndef NGB_FRAME_FRAME_H
#define NGB_FRAME_FRAME_H

#include "metal/shaders/combine.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace ngb::frame
{

using Matrix = std::array<float, 16>;
using Color = std::array<float, 4>;
constexpr Matrix identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
constexpr Color white{1, 1, 1, 1};

struct ImageVersion {
    uint64_t revision;
};

// new contents always have independent storage
struct Image {
    const ImageVersion version;
    const uint32_t width, height;
    const std::vector<uint8_t> rgba;
    // after level zero. an image has no level that it does not bring
    const std::vector<std::vector<uint8_t>> mips{};
};

using Texture = std::shared_ptr<const Image>;

Texture make_texture(uint32_t width, uint32_t height,
                     std::span<const uint8_t> rgba,
                     std::vector<std::vector<uint8_t>> mips = {},
                     uint64_t revision = 1);

struct Vertex {
    float x, y, z;
    float u = 0, v = 0;
    Color color = white;
    float nx = 0, ny = 0, nz = 1;
    float rhw = 1; // of a screen vertex. any other has its w here
    float mask_u = 0, mask_v = 0; // the second stage UV
    std::array<float, 4> extra_uv{}; // stages two and three
    Color specular{};
};

enum class Primitive { triangles, strip };
enum class Blend {
    opaque,
    alpha,
    add,
    one_add,
    premultiplied,
    constant,
    constant_add,
    constant_alpha,
    invert,
    shade, // the target times the color, and the color times what it lacks
    count
};
enum class BlendOperation { add, reverse_subtract, count };
enum class Cull { none, clockwise };
enum class Stencil {
    keep,
    replace, // low two bits
    invert,
    equal_zero,
    equal,
    replace_all,
    equal_zero_all,
    mark, // sets the high bit alone, and leaves no color
    unmarked, // where the high bit is not set
    count
};

enum class Filter { nearest, linear };
// Which level of an image a sample reads. It is the first one, the one nearest
// in size, or a mix of the nearest two.
enum class MipFilter { none, nearest, linear };

struct Stage {
    Combine rgb = Combine::current;
    Combine alpha = Combine::current;
    float lod_bias = 0;
    MipFilter mips = MipFilter::nearest;
};
enum class Address { clamp, repeat, mirror };
enum class Aspect { wide, standard };
// Moves a surface back from the eye by this many steps of the depth buffer, and
// by this many times what its own depth gains from one pixel to the next.
struct DepthOffset {
    float steps = 0, slopes = 0;
};

struct Fog {
    Color color;
    // D3DFOG_NONE, EXP, EXP2 or LINEAR. With NONE each vertex brings the share
    // of its own color that shows, in the alpha of its specular color.
    int mode;
    float start, end, density;
};

// Moves where the first stage looks into its image, as the chip does for a
// PS_TEXTUREMODES_BUMPENVMAP. The last layer is a map of slopes, read at the
// last two numbers of extra_uv. It has one slope across in red and one down in
// green, each from -1 at a byte of 1 to 1 at 255. The way across is the first
// slope times the first number and the second times the third. The way down
// takes the second and the fourth number. The other stages look where the
// vertices say.
struct Bend {
    std::array<float, 4> matrix{};
    // Lays what a mirror sees over the first image, in place of the stages. The
    // second image has it, and the alpha of the third says how much of it there
    // is in place of the first. The map moves both of these places as well, by
    // a matrix each. The fog lies over the first image alone.
    struct Mirror {
        std::array<float, 4> seen{}, share{};
    };
    std::optional<Mirror> mirror{};
};

// Darkens what lies in a shadow. Each vertex brings its place in the image of
// an earlier depth pass in extra_uv, across and down from 0 to 1 and then a
// depth, all three still to be divided by the fourth number. Light reaches the
// point if the image lies there at least as far, and outside the image lies the
// greatest depth. A filter mixes the answers of the texels, not their depths.
// From one half on the draw's color is level plus lit. Below, it is level plus
// that share of shaded. Its alpha is always zero.
struct Receiver {
    uint32_t depth_image = 0;
    std::array<float, 3> level{}, shaded{}, lit{};
};

// A pixel shader of the game's screen filter, in place of the stages. What it
// adds up is cut to between 0 and 1.
struct ScreenFilter {
    enum class Kind {
        // Each stage's sample times its number, two and two. Each of the two
        // sums is cut as well before the last one.
        taps,
        // Twice what the first sample and the numbers have above one half.
        lift,
        // The second image, at a place that the first one moves. Red and green
        // count from -1 to 1 and push it by the first two numbers. Blue counts
        // the same way and scales the place itself. The last number is alpha.
        warp
    };
    Kind kind;
    std::array<float, 4> numbers{};
};

struct State {
    // p * world * view_projection. screen vertices use pixel edges and rhw
    Matrix world = identity;
    Matrix view_projection = identity;
    Primitive primitive = Primitive::triangles;
    Texture texture;
    Blend blend = Blend::opaque;
    BlendOperation blend_operation = BlendOperation::add;
    Filter filter = Filter::nearest;
    Address address = Address::clamp;
    bool depth_test = true;
    bool depth_write = true;
    bool alpha_test = false;
    uint8_t alpha_ref = 0;
    bool screen = false;
    // positive numbers sample a snapshot taken earlier in this frame
    uint32_t snapshot = 0;
    Cull cull = Cull::none;
    Stencil stencil = Stencil::keep;
    uint8_t stencil_ref = 0;
    uint32_t stage_count = 0;
    std::array<Stage, 4> stages{};
    std::array<std::optional<Address>, 4> stage_address{};
    std::array<std::optional<Filter>, 4> stage_filter{};
    std::array<Texture, 3> layers{}; // the first stage uses texture
    Color factor = white;
    Color blend_color = white;
    bool bump = false;
    DepthOffset depth_offset{};
    std::optional<Fog> fog{};
    std::optional<Matrix> projector{}; // world -> normalized projective UV
    std::array<uint32_t, 3> layer_snapshots{};
    std::optional<Receiver> receiver{}; // takes no other color
    std::optional<Bend> bend{};
    // The first image has its place in the first two numbers of extra_uv over
    // the last one.
    bool divided = false;
    std::optional<ScreenFilter> screen_filter{};
    // From 1 on, the number of the Counts that the samples of this draw are
    // added to. Such a draw leaves no color.
    uint32_t counter = 0;
};

// A draw has a number that no picture can show, as one that is not finite. The
// game's own arithmetic can give one, unlike the other faults found here.
struct BadNumber : std::invalid_argument {
    using std::invalid_argument::invalid_argument;
};

// the constructor checks indices and vertex attributes exactly once. any
// change, including a lighting or skinning update, creates a new allocation
struct MeshData {
    MeshData(std::vector<Vertex> vertices, std::vector<uint32_t> indices);
    const std::vector<Vertex> vertices;
    const std::vector<uint32_t> indices;
    bool screen_ready() const
    {
        return screen_ready_;
    }

  private:
    bool screen_ready_ = true;
};

using Geometry = std::shared_ptr<const MeshData>;

struct Draw {
    State state;
    Geometry geometry;
    // these views point only into geometry, which this draw owns
    std::span<const Vertex> vertices;
    std::span<const uint32_t> indices;
};

// What a frame holds before its first draw. A depth pass has no color.
struct Clear {
    std::optional<Color> color{{0, 0, 0, 1}};
    float depth = 1;
    uint8_t stencil = 0;
};

class Frame;
// How many frames can lie one inside the other, below the outermost. Menus copy
// the screen again and again before a picture without a copy ends the chain,
// and each copy adds two.
constexpr unsigned nesting_limit = 32;

// One identity per image that a frame keeps for a later one.
struct Capture {
};

// Where a frame takes an image. Its place in the list, from 1 on, is the number
// of the image.
struct Boundary {
    // read takes an image that an earlier frame kept, and outer one of the
    // frame around this one.
    enum class Action { snapshot, read, render, outer };
    Action action;
    uint32_t draws; // all draws before this boundary
    std::shared_ptr<const Frame> nested{};
    std::shared_ptr<const Capture> retained{};
    uint32_t outer = 0; // its number in the frame around this one
};

// How many samples passed the tests of the draws with a State::counter. The
// renderer answers on a thread of its own once the GPU is done with the frame.
class Counts
{
  public:
    // By counter, the first at 0. Null until then.
    const std::vector<uint64_t> *samples() const
    {
        return known_.load(std::memory_order_acquire) ? &samples_ : nullptr;
    }
    // A frame that is drawn again has the same answer, so the first one stays.
    void answer(std::vector<uint64_t> samples);

  private:
    std::vector<uint64_t> samples_;
    std::atomic<bool> known_{false};
};

// The level that the screen shows for each level of a color channel.
using Gamma = std::array<uint8_t, 256>;
inline constexpr Gamma plain_gamma = [] {
    Gamma ramp{};
    std::iota(ramp.begin(), ramp.end(), uint8_t(0));
    return ramp;
}();

class Frame
{
  public:
    uint32_t width() const
    {
        return width_;
    }
    uint32_t height() const
    {
        return height_;
    }
    const Clear &start() const
    {
        return start_;
    }
    Color clear() const
    {
        return start_.color.value_or(Color{});
    }
    // Whether this is a depth pass, which has no color at all.
    bool depth_only() const
    {
        return !start_.color;
    }
    Aspect aspect() const
    {
        return aspect_;
    }
    std::span<const Draw> draws() const
    {
        return draws_;
    }
    std::span<const Boundary> boundaries() const
    {
        return boundaries_;
    }
    const Gamma &gamma() const
    {
        return gamma_;
    }
    // How many frames lie one inside the other below this one.
    unsigned nesting() const
    {
        return nesting_;
    }
    // Whether it takes images of a frame around it, and so belongs to that one.
    bool reads_outer() const;
    struct Kept {
        uint32_t image;
        std::shared_ptr<const Capture> token;
    };
    // The images that the renderer keeps from this frame for later ones.
    std::span<const Kept> kept() const
    {
        return kept_;
    }
    // Where the renderer leaves what it counts, or null if nobody asked.
    const std::shared_ptr<Counts> &counts() const
    {
        return counts_;
    }

  private:
    friend class Builder;
    Frame(uint32_t width, uint32_t height) : width_(width), height_(height)
    {
    }
    uint32_t width_, height_;
    Clear start_;
    Aspect aspect_ = Aspect::wide;
    std::vector<Draw> draws_;
    std::vector<Boundary> boundaries_;
    std::vector<Kept> kept_;
    std::shared_ptr<Counts> counts_;
    Gamma gamma_ = plain_gamma;
    unsigned nesting_ = 0;
};

class Builder
{
  public:
    explicit Builder(uint32_t width = 720, uint32_t height = 480);
    uint32_t width() const
    {
        return frame_.width();
    }
    uint32_t height() const
    {
        return frame_.height();
    }
    // Begin a pass that keeps only depth, for an image of this size cleared
    // whole. It takes draws alone and reads no image, so that what it holds
    // depends on nothing around it.
    static Builder depth_pass(uint32_t width, uint32_t height, float depth,
                              uint8_t stencil);
    void clear(Color color);
    void gamma(const Gamma &ramp);
    void aspect(Aspect aspect);
    void draw(const State &state, std::span<const Vertex> vertices,
              std::span<const uint32_t> indices = {});
    void draw_mesh(const State &state, Geometry geometry);
    uint32_t snapshot();
    // An image of a finished picture. Several frames can share the picture, and
    // the renderer draws it once for all of them.
    uint32_t image(std::shared_ptr<const Frame> picture);
    // An image that the frame around this one has under this number. Only the
    // image() of that frame can take this one.
    uint32_t outer(uint32_t number);
    // Have the renderer keep an image as long as anybody has its token. That
    // is how a frame builds on the one before without holding it.
    std::shared_ptr<const Capture> keep(uint32_t image);
    // An image that an earlier frame kept. A renderer that has not drawn that
    // frame leaves out each draw that reads it.
    uint32_t kept(std::shared_ptr<const Capture> token);
    // Fill an image from a finished depth pass, for State::receiver in the
    // draws from here on. Several frames can share a pass.
    uint32_t depth_image(std::shared_ptr<const Frame> pass);
    // Have the renderer count for the draws with a State::counter. It leaves
    // them out of a frame that nobody asked this for, and of one that it draws
    // as an image of another.
    void count();
    Frame finish();

  private:
    Frame frame_;
    std::vector<uint32_t> depth_images_; // which images are, in order
    uint32_t capture(Boundary operation);
    void need_color() const;
};

// center the largest fitting picture, rounding to the nearest pixel
struct Rectangle {
    uint32_t x, y, width, height;
    bool operator==(const Rectangle &) const = default;
};

Rectangle destination(Aspect aspect, uint32_t width, uint32_t height);

} // namespace ngb::frame
#endif
