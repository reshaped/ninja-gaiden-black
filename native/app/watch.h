// What a test sees of a session while it runs. A session that somebody plays
// leaves every call empty, and nothing here is kept for a test that is not
// there.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace ngb
{
class SourceFrame;
namespace frame
{
class Frame;
struct MeshData;
} // namespace frame
} // namespace ngb

// Where a strip goes. The game fills two textures with shadows, the focus
// unit's and the one for the casters that a stage lists.
enum class StripTarget { screen, buffer, mirror, focus, casters };

// What became of a strip in the picture.
enum class StripUse {
    caster, // it joined the pass that fills a shadow buffer
    // It has another target, or it went to the screen outside of the queue.
    elsewhere,
    receiver, // it joined, and receives a shadow
    colored, // it joined through any other vertex program
    program, // left out, for a vertex program that is off or not translated
    joined,
    counted, // it joined, to count what of it can be seen for a light
    unseen // left out, because it writes nothing or came before any normal
};

// The same calls that a picture gets, after it has taken each.
class PictureWatch
{
  public:
    virtual ~PictureWatch() = default;
    virtual void start() = 0;
    virtual void clear(unsigned argb) = 0;
    virtual void commands(const volatile unsigned *at,
                          const volatile unsigned *end) = 0;
    virtual void strip(std::span<const uint16_t> indices, StripUse use) = 0;
    virtual void movie() = 0;
    virtual void quad(std::span<const std::byte> data, unsigned stride) = 0;
    // Lines from place to place on the screen that joined the picture.
    virtual void lines(std::span<const std::byte> data, unsigned stride) = 0;
    // Vertices of the world without indices that joined the picture.
    virtual void shape(unsigned type, std::span<const std::byte> data,
                       unsigned stride) = 0;
    // The same over a copy of the screen or what a mirror sees.
    virtual void held_shape(unsigned type, std::span<const std::byte> data,
                            unsigned stride) = 0;
    // Any other draw without indices into a target other than the screen. It
    // has no data unless it has four corners there.
    virtual void copied(std::span<const std::byte> data, unsigned stride) = 0;
    // Any other draw without indices, which the picture does not show.
    virtual void left_out() = 0;
    // A mesh that the port adds, to the picture itself or to a copy in it.
    virtual void
    addition(const std::shared_ptr<const ngb::frame::MeshData> &mesh,
             bool in_copy) = 0;
    virtual void finish(const ngb::SourceFrame &source,
                        const ngb::frame::Frame &frame) = 0;
    // A turn went on without a picture.
    virtual void forget() = 0;
};

struct DeviceCalls;

struct SessionWatch {
    // A turn is over but for the wait for its blanks. before is from its start.
    void (*turn)(const DeviceCalls &before) = nullptr;
    void (*blank)() = nullptr;
    // A frame is over. It queued this many words of commands, and the buffer
    // holds room.
    void (*commands)(size_t queued, size_t room) = nullptr;
    void (*strip)(StripTarget target, unsigned count) = nullptr;
    void (*vertices)(unsigned type, unsigned count, const void *data,
                     unsigned stride) = nullptr;
    void (*movie_picture)() = nullptr;
    void (*flicker_filter)(unsigned level) = nullptr;
    void (*luma_filter)() = nullptr;
    void (*vertex_program)(unsigned address) = nullptr;
    void (*av_pack)() = nullptr;
    void (*reverb)(int preset) = nullptr;
    PictureWatch *picture = nullptr;
};
inline SessionWatch session_watch;
