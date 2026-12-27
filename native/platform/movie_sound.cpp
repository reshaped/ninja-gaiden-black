#include "movie_sound.h"
#include "adx/adxrna.h"
#include "adx/adxsjd.h"
#include "adx/adxt.h"
#include <sj.h>
#include <climits>
#include <stdexcept>
#include <utility>

namespace
{
// As much as the SDK takes from the movie's own work block. The joint with the
// compressed track lies outside it.
constexpr int work_bytes = 0x81c0;
// More than the library needs to fill a ring.
constexpr int most_passes = 64;
} // namespace

namespace ngb
{
MovieSound::MovieSound()
    : work(std::make_unique<char[]>(work_bytes)),
      adxt(ADXT_Create(ADXT_MAX_NCH, work.get(), work_bytes))
{
    if (!adxt) {
        throw std::runtime_error("no ADX player for a movie");
    }
    // The movie, not the player, reacts to a fault in the sound.
    ADXT_SetAutoRcvr(adxt, ADXT_RMODE_NOACT);
}

MovieSound::~MovieSound()
{
    ADXT_Destroy(adxt);
    if (joint) {
        joint->vtbl->Destroy(joint);
    }
}

// A movie shows its first picture once its sound is ready as well. The device
// has every picture at once, so give this player the passes that it needs here.
// It is held until its ring is full, and starts with the first picture.
void MovieSound::start(std::vector<uint8_t> data)
{
    if (joint || data.empty() || data.size() > INT_MAX) {
        throw std::runtime_error("invalid sound track of a movie");
    }
    track = std::move(data);
    joint = SJMEM_Create(track.data(), int(track.size()));
    if (!joint) {
        throw std::runtime_error("no joint for a movie's sound");
    }
    ADXT_StartSj(adxt, joint);
    ADXT_TermSupply(adxt);
    ADXT_Pause(adxt, 1);
    for (int pass = 0; ADXT_GetStat(adxt) != ADXT_STAT_PLAYING; ++pass) {
        if (pass == most_passes || ADXT_GetStat(adxt) == ADXT_STAT_ERROR) {
            throw std::runtime_error("a movie's sound did not start");
        }
        ADXSJD_ExecHndl(adxt->sjd);
        ADXT_ExecHndl(adxt);
        ADXRNA_ExecServer();
    }
    ADXT_Pause(adxt, 0);
    ADXRNA_ExecServer();
}

void MovieSound::stop()
{
    ADXT_Stop(adxt);
}
} // namespace ngb
