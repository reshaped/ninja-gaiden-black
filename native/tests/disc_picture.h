#pragma once
#include "app/picture.h"
#include "frame/frame.h"
#include <map>
#include <memory>
#include <optional>
#include <string_view>

struct D3DResource;
struct Model;
class PictureWatch;
namespace ngb::mac
{
class Window;
}
extern const char *picture_path;
// Whether a run without a window draws each picture as it comes, for what the
// game hears back from it. NGB_TEST_DRAWN sets this.
extern bool draw_pictures;
extern thread_local ngb::mac::Window *presentation_window;
// The window of a session that begins at the first fight. It gets no picture
// until the run is there. A test's window is not shown and closes by itself.
struct FightSession {
    ngb::mac::Window *window;
    bool shown;
};
extern thread_local FightSession fight_session;
inline bool pictures_enabled()
{
    return presentation_window || picture_path || stream_pictures;
}
void check_image_reuse();
void check_image_surface();
// The tests' look at each picture as it is built.
PictureWatch *watch_pictures();
// What show_picture does in a run of the tests. A window shows each picture. A
// run without a window builds them alike, and latest_picture is the last. When
// no pictures are enabled, the one that a test began waits for picture_take.
void take_picture(std::shared_ptr<const ngb::frame::Frame> picture);
// Build a picture of the next turn, or of what is drawn from here on.
void picture_begin(unsigned turn);
void picture_screen(const char *label, unsigned turn);
// The same, begun as each frame of the game begins, with a clear to a color.
void picture_frame(const char *label, unsigned color);
const ngb::frame::Frame &latest_picture();
// Which of its draws the port added.
const std::vector<size_t> &latest_additions();
// Draw the pictures kept so far. There must be this many.
void check_screen_pictures(unsigned count = 3);
// Whether a vertex buffer is one of a model's own.
bool belongs_to_model(Model &model, const D3DResource *buffer);
bool belongs_to_player(D3DResource *buffer);
// How many draws the picture picture_screen began has left out so far.
unsigned picture_skipped();
// The states it drew without so far, by name, and in how many draws.
std::map<std::string_view, unsigned> picture_untranslated();
// Finish that picture, for a test that reads it itself.
ngb::frame::Frame picture_take();
void check_pictures();

// A pass that filled one of the game's shadow buffers in a picture, and the
// matrix by which the game's receivers look a point of the world up there.
struct ShadowPass {
    const char *name;
    std::shared_ptr<const ngb::frame::Frame> pass;
    ngb::frame::Matrix texels;
};
// Those of latest_picture.
const std::vector<ShadowPass> &latest_shadows();
// What such a pass left in its image. Depths are in steps of 24 bits.
struct ShadowReport {
    unsigned triangles = 0, covered = 0;
    double nearest = 0xffffff, deepest = 0;
    unsigned loose = 0; // rounding explains more than 1/256 of the range here
    unsigned wrong = 0; // farther off than rounding explains
    double worst = 0; // by how much, at most
};
// Fill the same triangles here and compare each texel.
ShadowReport check_shadow(const ShadowPass &shadow,
                          std::span<const float> depths);

struct Picture {
    unsigned turn;
    ngb::frame::Frame frame;
    std::vector<size_t> subject;
    const char *screen = nullptr;
    bool movie = false; // only a movie frame, one texel to a pixel
    float shape = 0; // width over height of the view the game projected
    std::vector<ShadowPass> shadows{};
};

bool picture_device();
void render_pictures(std::span<const Picture> pictures, const char *directory,
                     const char *shaders);
// Draw a picture as a window would, on a renderer that stays. It waits for the
// picture two before this one.
void draw_picture(const ngb::frame::Frame &frame, const char *shaders);
// The finished frame as RGBA, top row first. The filter that smooths the edges
// of the world is off, so a covered pixel has exactly its own color.
std::vector<uint8_t> frame_pixels(const ngb::frame::Frame &frame,
                                  const char *shaders);
// The last of these frames, after one renderer has drawn them all in order.
std::vector<uint8_t> frame_pixels(std::span<const ngb::frame::Frame> frames,
                                  const char *shaders);
// How many pixels the last of these pictures changes when check_pictures draws
// it again without leaving any draw out. The answer has to be none.
size_t redrawn_pixels(std::span<const ngb::frame::Frame> frames,
                      const char *shaders);
// How many pixels of the finished frame these of its draws change.
size_t pixels_changed_by(const ngb::frame::Frame &frame,
                         std::span<const size_t> draws, const char *shaders);
// Write each finished frame to the directory by its number, as the app shows
// it.
void save_frames(std::span<const ngb::frame::Frame> frames,
                 const char *directory, const char *shaders);
// The image of a depth pass, from 0 to 1, top row first.
std::vector<float> pass_depths(const ngb::frame::Frame &pass,
                               const char *shaders);
struct Area {
    unsigned left, top, right, bottom;
};
// Where a window of this size shows the frame's bright pixels.
Area window_area(const ngb::frame::Frame &frame, unsigned width,
                 unsigned height, const char *shaders);
