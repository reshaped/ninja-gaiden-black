#pragma once

#include "sound/movie.h"
#include <cstdint>
#include <cstddef>
#include <memory>
#include <vector>

namespace ngb::mac
{

struct Picture {
    uint32_t width, height;
    std::vector<uint8_t> rgba;
    uint64_t start, end; // presentation interval in 90 kHz ticks
    unsigned number;
};

class Movie
{
  public:
    explicit Movie(movie::Streams program);
    ~Movie();

    // pull presentation order frames from a demultiplexed MPEG stream
    bool next(Picture &picture);
    uint64_t duration_ticks() const;

  private:
    struct Decoder;
    std::unique_ptr<Decoder> decoder;
};

} // namespace ngb::mac
