#pragma once
#include <cri_adxt.h>
#include <cstdint>
#include <memory>
#include <vector>

namespace ngb
{
// A movie's player of the ADX library. The SDK makes one with each movie, and
// the game sets its mix bins before the movie starts.
class MovieSound
{
  public:
    MovieSound();
    ~MovieSound();
    MovieSound(const MovieSound &) = delete;
    MovieSound &operator=(const MovieSound &) = delete;
    ADX_TALK *player() const
    {
        return adxt;
    }
    // Play the movie's ADX track from its first sample. The first blank after
    // this hears it.
    void start(std::vector<uint8_t> track);
    void stop();

  private:
    std::unique_ptr<char[]> work;
    ADX_TALK *adxt;
    // The library reads the track in place, through a joint of its own.
    std::vector<uint8_t> track;
    SJ_OBJ *joint{};
};
} // namespace ngb
