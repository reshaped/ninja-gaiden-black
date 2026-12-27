#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// The way from the game's mix to a sound device that keeps its own time. One
// thread pushes and another renders. Neither waits for the other, and render
// asks the system for nothing. Nothing here knows the game or the Mac.
namespace ngb::sound
{
class OutputQueue
{
  public:
    // The frames kept ready beyond the largest number asked for at once. Two
    // blanks can come together, and then none for as long as both last. That
    // leaves about 10 ms for the next two to be late.
    static constexpr unsigned reserve = 1536;
    // A blank that has no room is lost. That leaves no click, because render
    // throws a queue of this length away long before it comes to the gap.
    static constexpr unsigned capacity = 1 << 15;
    // The most frames at once that the target makes room for. The two devices
    // of the Mac this was written on allow no more than this, and others may. A
    // target near the capacity would be out of reach, and all would stay
    // silent.
    static constexpr unsigned most_at_once = 4096;
    // Sound starts and ends over 5 ms.
    static constexpr unsigned fade = 240;
    // The device's clock is met by playing at most this much faster or slower.
    static constexpr double most_correction = .005;

    OutputQueue() : ring(capacity)
    {
    }

    // Two samples a frame of 48 kHz, left first.
    void push(std::span<const int16_t> mix);

    // Fill both sides with what comes next, or with silence while the queue has
    // too little to begin with.
    void render(float *left, float *right, unsigned frames);
    // Forget what is queued and how much was asked for at once, for another
    // device. It can take a while to ask for the first frames, and what is
    // queued by then is forgotten as well. Only while nobody renders.
    void restart();

    unsigned queued() const;
    // The frames that render tries to find queued. Only for its thread.
    unsigned target() const
    {
        return reserve + largest;
    }
    bool silent() const
    {
        return !playing.load(std::memory_order_acquire);
    }

  private:
    using Frame = std::array<int16_t, 2>;
    void begin();
    void forget();
    void take();

    std::vector<Frame> ring;
    // Frames since the start. Each has one writer, on a cache line of its own.
    alignas(128) std::atomic<uint64_t> written{};
    alignas(128) std::atomic<uint64_t> taken{};
    std::atomic<bool> playing{};
    bool fresh = true;
    unsigned largest{}; // number asked for at once, up to most_at_once
    // Four frames in a row, and the place between the middle two.
    std::array<Frame, 4> row{};
    double place{};
    double average{};
    int gain{}; // of fade
    bool ending{};
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
};
} // namespace ngb::sound
