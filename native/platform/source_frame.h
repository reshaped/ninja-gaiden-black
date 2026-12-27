#pragma once

#include "frame/frame.h"
#include "push_commands.h"
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

struct D3DResource;
struct D3DSurface;
struct D3DTexture;
namespace ngb::content
{
struct XprResource;
}

namespace ngb
{
class VertexProgram;
struct BentLook;

// What a draw asked for that no picture can express.
struct Unsupported : std::runtime_error {
    Unsupported(const char *state, unsigned value);
    const unsigned value;
    const char *const state; // its name, which outlives a run
};
// Stops a picture at such a state.
[[noreturn]] void unsupported(const char *state, unsigned value);

// What the game's depth textures hold. The chip keeps that from one turn to the
// next, and the game counts on it, so this outlives a picture.
class DepthTextures
{
  public:
    using Pass = std::shared_ptr<const frame::Frame>;
    void fill(const D3DResource &texture, Pass pass);
    // The game went on without a picture. It may have filled any of them.
    void forget();
    // A pass that gives an image the depths that the texture has now. That is
    // the last one that filled it, or a clear to what its file brought. Stops
    // the picture where neither is known.
    Pass contents(D3DTexture &texture);
    // Drops what lay in files that are gone.
    void end_frame();

  private:
    struct Kept {
        Pass pass;
        unsigned load; // of the texture's file, as model_load has it
    };
    std::unordered_map<const D3DResource *, Kept> kept_;
    unsigned forgotten_ = 0; // the last file that was there at the time
};

// What the game's two screen textures and its mirrors hold, and the pictures
// that it can copy there. The game shows them for many turns, so this outlives
// a picture. A picture stands for the pixels that it comes to, whether or not a
// display ever showed it.
class ScreenTextures
{
  public:
    using Picture = std::shared_ptr<const frame::Frame>;
    // The chip has drawn a picture into the buffer that lies here.
    void drew(unsigned buffer, Picture picture)
    {
        drawn_[buffer] = std::move(picture);
    }
    // The last one that it drew there, or null.
    Picture drawn(unsigned buffer) const;
    void fill(const D3DResource &texture, Picture picture);
    // What the game drew there out of a picture under way. The renderer keeps
    // the image, so that a trail does not hold every picture that it began in.
    using Image = std::shared_ptr<const frame::Capture>;
    void fill(const D3DResource &texture, Image image);
    // Something went there that no picture has.
    void lose(const D3DResource &texture)
    {
        kept_.erase(&texture);
    }
    // Both are null where it is not known.
    Picture contents(const D3DResource &texture) const;
    Image image(const D3DResource &texture) const;
    // The game went on without a picture.
    void forget()
    {
        drawn_.clear();
        kept_.clear();
    }
    // Drops what lay in files that are gone.
    void end_frame();

  private:
    struct Contents {
        Picture picture;
        Image image;
        unsigned load; // of the texture's file, as model_load has it
    };
    const Contents *find(const D3DResource &texture) const;
    std::unordered_map<unsigned, Picture> drawn_;
    std::unordered_map<const D3DResource *, Contents> kept_;
};

// Resource headers can be reused when a file is unloaded. An address
// only identifies a candidate. Every lookup verifies the decode inputs.
class SourceImages
{
  public:
    frame::Texture resolve(const content::XprResource &page,
                           std::span<const std::byte> colors = {});
    // The stages of the draw from this one on, which become the frame's own
    // from its first on.
    // A stage can also show the game's copy of its screen. held names the
    // image of one in the frame, or 0 where no picture has what it holds.
    using Held = std::function<uint32_t(const D3DResource &)>;
    void material(frame::State &state, unsigned first = 0,
                  const Held &held = {});
    void end_frame();
    // The game went on without a picture. What the chip drew is not known.
    void forget()
    {
        depths.forget();
        screens.forget();
    }
    DepthTextures depths;
    ScreenTextures screens;

  private:
    struct Copy {
        frame::Texture image;
        unsigned format, size;
        std::vector<std::byte> data, colors;
        bool used;
    };
    std::unordered_map<uintptr_t, Copy> copies_;
};

// Translate the active SDK blend registers, including the operation and
// constant color, at the draw that consumes them.
void source_blend(frame::State &state);

// Translate the active stencil registers and the color mask that goes with
// them.
void source_stencil(frame::State &state);

// Capture on the game thread at submission, while the device bindings and
// writable vertex buffers still belong to this draw. Only the frame escapes.
class SourceFrame
{
  public:
    explicit SourceFrame(SourceImages &images);
    // The color, as A8R8G8B8, that the game cleared the frame to before it
    // drew.
    void clear(unsigned argb);
    void movie();
    // A draw that writes no color, depth or stencil only counts pixels for a
    // visibility test. It leaves the picture alone, adds to skipped() and
    // returns false.
    bool strip(std::span<const uint16_t> indices);
    // The strips of the visibility tests that the game makes while it draws the
    // picture. The renderer counts how many samples of each test can be seen.
    struct Test {
        std::optional<unsigned> report; // once the game has ended the test
        // It comes before the scene, so it counts all that the strips cover.
        bool whole = true;
        // Only tests with a draw get a GPU counter. Empty tests see zero.
        uint32_t counter = 0;
        uint64_t samples(std::span<const uint64_t> counts) const
        {
            return counter && counter <= counts.size() ? counts[counter - 1]
                                                       : 0;
        }
    };
    const std::vector<Test> &tests() const
    {
        return tests_;
    }
    // A strip that strip() left out joins the test that is open. Returns false
    // without one, or where the picture cannot express the draw.
    bool test_strip(std::span<const uint16_t> indices);
    // A strip that goes through a vertex program of the game's own. It joins
    // the picture if it receives a shadow, if the program only places and
    // colors its vertices, or if a pixel shader bends what it shows by a map of
    // slopes. Any other is counted by name among the states not drawn, and
    // returns false.
    bool program_strip(std::span<const uint16_t> indices);
    // Vertices of the world that a draw brings itself, without indices. Lines,
    // strips, quad lists and sprites join the picture, and so does a strip with
    // the pixel shader of a shock wave. Any other kind, and any draw with a
    // state that the picture cannot express, is counted by name among the
    // states not drawn. Returns false for those, and for a draw that has
    // nothing in view.
    bool shape(unsigned type, std::span<const std::byte> data, unsigned stride);
    // The commands that the SDK queued between the last draw and the next one.
    // Only they show the clears of a depth buffer.
    void commands(const volatile unsigned *at, const volatile unsigned *end);
    // A strip for a texture that keeps only depth joins the pass that fills the
    // texture. A clear of all of it begins that pass, and the next strip of the
    // picture itself ends it. One of the game's shadow buffers has a pass from
    // its clear alone. Returns false for a strip with another target.
    bool depth_strip(std::span<const uint16_t> indices);
    // The depth image that this picture has of each such texture so far.
    struct DepthImage {
        uint32_t id;
        bool kept; // from a turn before this picture's
    };
    const std::map<const D3DResource *, DepthImage> &depth_images() const
    {
        return depth_images_;
    }
    // Four corners on the screen, with an image from a bank, a texture that the
    // game has drawn into, or none. Returns false for another image.
    bool screen_quad(std::span<const std::byte> data, unsigned stride);
    // The lines of the menus. Each two places on the screen are the ends of
    // one, with a color at each end. Returns false, and counts it by name,
    // where the picture cannot express the draw.
    bool screen_lines(std::span<const std::byte> data, unsigned stride);
    bool dock_quad(std::span<const std::byte> data, unsigned stride);
    // Four corners that lay a picture, or what the game has made of one, into a
    // texture. The picture can be an earlier one or this one so far. Returns
    // false for any other draw into a texture, and then nobody knows what the
    // texture holds.
    bool screen_copy(std::span<const std::byte> data, unsigned stride);
    // A missing draw can leave a mirror usable. An empty draw leaves any
    // destination usable. Only a damaged copy must be invalidated.
    struct HeldDraw {
        bool joined;
        bool keep;
    };
    HeldDraw held_strip(std::span<const uint16_t> indices);
    HeldDraw held_shape(unsigned type, std::span<const std::byte> data,
                        unsigned stride);
    // Why this picture lacks a draw, or shows it other than the game asked. The
    // name is that of the state or of the draw. A draw can have more than one.
    struct Example {
        int turn, task;
        unsigned target, primitive, shader, value;
    };
    struct Loss {
        unsigned draws = 0;
        std::optional<Example> first; // none for a clear
    };
    using Losses = std::map<std::string_view, Loss>;
    const Losses &omitted() const
    {
        return omitted_;
    }
    const Losses &approximated() const
    {
        return approximated_;
    }
    // The next losses are those of this draw.
    void begin_submission(int turn, int task, unsigned primitive);
    // The picture did not take the draw. Name that if nothing has.
    void leave_out();
    // A mesh that the port adds to the game's picture, after the draws so far.
    // The state takes it to clip space like the game's own matrices, and it
    // lands on the screen as a strip would. It leaves all else as it was.
    //
    // While the game draws into a copy of this picture so far, the mesh joins
    // that instead. Nothing hides it there, because a copy has no depth.
    // Returns false where there is no copy to join.
    bool addition(frame::State state, frame::Geometry mesh);
    unsigned skipped() const
    {
        return skipped_;
    }
    std::shared_ptr<const frame::Frame> finish();

  private:
    void count_untranslated(const frame::State &state, unsigned first = 0);
    // The same for a draw that reads the images of these stages of the chip,
    // one bit each.
    void count_untranslated_of(const frame::State &state, unsigned read,
                               bool smooth_line = false);
    struct Vertices;
    void draw(frame::Builder &into, std::span<const uint16_t> indices);
    void draw(frame::Builder &into, const Vertices &from,
              std::vector<uint32_t> elements,
              frame::Primitive primitive = frame::Primitive::strip);
    // The stages of a draw in the world, from this one on. The draw goes into
    // the picture or into a copy of it.
    void material(frame::State &state, frame::Builder &into,
                  unsigned first = 0);
    // Draw, or count by name what the picture cannot express.
    template <class Draw> bool attempt(Draw draw);
    template <class Draw> bool numbers_good(Draw draw);
    bool draw_shape(frame::Builder &into, unsigned type, const Vertices &from);
    // Run each vertex and take what the program gives it besides its place.
    template <class Take>
    std::vector<frame::Vertex> run_program(const VertexProgram &program,
                                           const Vertices &from,
                                           Take take) const;
    bool draw_program(const VertexProgram &program,
                      std::span<const uint16_t> indices);
    void image(frame::State &state, unsigned stage, unsigned from);
    // Show an image through a map of slopes. Returns the chip's stages that the
    // draw reads, one bit each.
    unsigned bend(frame::State &state, const BentLook &look);
    bool draw_ripple(frame::Builder &into, const BentLook &look,
                     const Vertices &from);
    bool draw_bent(const VertexProgram &program,
                   std::span<const uint16_t> indices);
    void draw_placed(const frame::State &state,
                     std::vector<frame::Vertex> vertices,
                     std::vector<uint32_t> elements);
    bool draw_strip(frame::Builder &into, const Vertices &from);
    bool draw_lines(frame::Builder &into, const Vertices &from, bool strip);
    bool draw_sprites(frame::Builder &into, const Vertices &from);
    bool draw_quad(frame::Builder &into, frame::State &state,
                   std::span<const std::byte> data, unsigned stride,
                   float across = 1, float down = 1);
    void begin(const D3DSurface &target, const SurfaceClear &clear);
    void seal();
    bool warped_copy(const D3DTexture &texture, std::span<const std::byte> data,
                     unsigned stride);
    bool texture_copy(const D3DTexture &texture,
                      std::span<const std::byte> data, unsigned stride);
    bool has_image(const D3DResource &texture) const;
    // Finish a pending pass if needed. Return the image number in this
    // picture if the game drew the texture, or 0.
    uint32_t resolve_image(const D3DResource &texture);
    // What the next draw into a texture goes on from. That is what it holds,
    // unless the draw covers all of it. Null if nobody knows what it holds.
    frame::Builder *held_target(const D3DTexture &texture, bool covered);
    void lose(const D3DResource &texture);
    // The game has cleared the texture of a mirror, and now draws there what
    // the mirror sees.
    void begin_mirror(const D3DTexture &texture, const SurfaceClear &clear);
    // What the mirror sees so far, if the chip draws for one.
    frame::Builder *mirror();

    frame::Builder picture_;
    SourceImages &images_;
    unsigned skipped_ = 0;
    std::vector<Test> tests_;
    uint32_t counters_ = 0;
    void note(const char *reason, unsigned value, bool approximation = false);
    Losses omitted_, approximated_;
    Example current_{};
    bool named_ = false; // whether the draw has a reason to be left out
    // The chip's target. A picture begins with the screen's, which needs no
    // words here.
    DrawTarget target_{};
    std::optional<SurfaceClear> cleared_; // of the target, since the last draw
    struct Pass {
        const D3DResource *texture;
        frame::Builder builder;
    };
    std::optional<Pass> pass_;
    std::map<const D3DResource *, DepthImage> depth_images_;
    std::optional<unsigned> buffer_; // where the chip draws this picture
    std::map<ScreenTextures::Picture, uint32_t> screen_images_;
    std::map<ScreenTextures::Image, uint32_t> kept_images_;
    // The textures that the game has drawn into out of this picture so far.
    struct Held {
        std::optional<frame::Builder> builder; // until a draw reads the texture
        uint32_t image = 0;
        bool mirror = false;
        ScreenTextures::Picture seen{}; // by the mirror, once builder is gone
    };
    std::map<const D3DResource *, Held> held_;
};
} // namespace ngb
