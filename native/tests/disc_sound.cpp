#include "disc_sound.h"
#include "archive_device.h"
#include "movie_device.h"
#include "content/disc.h"
#include "adx/adxrna.h"
#include "movie/player.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/movie.h"
#include "sound/stream.h"
#include "system/main.h"
#include <cri_adxt.h>
#include <cri_mwsfd.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <utility>

namespace
{
std::span<const uint8_t> octets(const std::vector<std::byte> &bytes)
{
    return {reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size()};
}

// The track that the game has chosen for the movie that plays.
AdxTrack movie_track()
{
    const auto &disc = ngb::mounted_disc();
    const auto &movie = ngb::movie_playback();
    auto parts = ngb::movie::demux(
        ngb::movie::Program(disc.file_size(movie.file),
                            [&](size_t at, size_t bytes) {
                                return disc.read_range(movie.file, at, bytes);
                            }),
        uint8_t(movie.channel));
    return decode_adx(parts.audio);
}

ADX_TALK *movie_sound()
{
    return movie_player ? static_cast<ADX_TALK *>(mwPlyGetAdxtHn(movie_player))
                        : nullptr;
}
} // namespace

AdxTrack disc_track(bool music, int number)
{
    int partition, file;
    (music ? music_places_hook : stream_places_hook)(number, &partition, &file);
    return decode_adx(octets(ngb::mounted_disc().read_member(partition, file)));
}

SoundWatch::SoundWatch(Tracks from) : tracks(std::move(from))
{
    before = ngb::listen([this](const ngb::BlankSound &blank) { hear(blank); });
}

SoundWatch::~SoundWatch()
{
    ngb::listen(std::move(before));
}

// Follow a player from the first blank after it began to play.
void SoundWatch::meet(ADX_TALK *player, const std::string &name, int times,
                      const std::function<AdxTrack()> &track)
{
    auto known = std::find_if(voices.begin(), voices.end(), [&](auto &voice) {
        return voice.player == player;
    });
    if (player->stat != ADXT_STAT_PLAYING && player->stat != ADXT_STAT_DECEND) {
        if (known != voices.end()) {
            voices.erase(known);
        }
        if (player->stat == ADXT_STAT_DECINFO ||
            player->stat == ADXT_STAT_PREP) {
            auto &wait = asked[player];
            if (wait.name != name) {
                wait = {name, unsigned(system_state.frame_count), 0};
            }
            wait.waited += !player->pause_flag;
        }
        return;
    }
    if (known != voices.end()) {
        return;
    }
    ExpectedStream expected(track());
    Heard first;
    first.name = name;
    first.turn = first.asked = unsigned(system_state.frame_count);
    if (const auto wait = asked.find(player); wait != asked.end()) {
        assert(wait->second.name == name);
        first.asked = wait->second.turn;
        first.waited = wait->second.waited;
        asked.erase(wait);
    }
    first.source = expected.source().frames();
    first.rate = expected.source().rate;
    first.loop_end = expected.source().loop_end;
    // A movie takes its volume and starts within one turn.
    const auto before = taken.find(player);
    voices.push_back({player, stretches.size(), std::move(expected), times,
                      before == taken.end() ? Taken{player->outvol, false}
                                            : before->second});
    stretches.push_back(std::move(first));
}

// One frame of the mix is not what the players that sound should add up to.
// Find the one that explains it by what the library does near the end of a
// track, with every other player as it should be.
void SoundWatch::differ(const std::vector<Voice *> &sounding, size_t mix_frame,
                        std::span<const int16_t, 2> mix,
                        std::span<const int64_t, 2> right)
{
    for (auto *voice : sounding) {
        auto &heard = stretches[voice->stretch];
        const auto frame = voice->expected.frame_at(mix_frame);
        const auto change = voice->expected.near_end(
            voice->now.volume, voice->times, mix_frame, right, mix);
        if (change == NearEnd::nothing) {
            continue;
        }
        (change == NearEnd::dropped ? heard.dropped : heard.overwritten) +=
            voice->last_wrong != frame;
        voice->last_wrong = frame;
        return;
    }
    for (auto *voice : sounding) {
        const auto frame = voice->expected.frame_at(mix_frame);
        auto &wrong = stretches[voice->stretch].wrong;
        if (wrong.empty() || wrong.back() != frame) {
            wrong.push_back(frame);
        }
    }
}

void SoundWatch::hear(const ngb::BlankSound &blank)
{
    // The whole mix is nothing but the sum of its parts. Compare the streams'
    // part alone, because the sounds of the banks can cover it.
    const auto mix = rounded(blank.streams);
    std::vector<int64_t> whole(blank.streams.begin(), blank.streams.end());
    for (size_t i = 0; i < whole.size(); ++i) {
        whole[i] += blank.sounds[i] + blank.reverb[i];
        own = (own ^ uint64_t(whole[i])) * 1099511628211U;
        whole[i] += blank.added[i];
        added += blank.added[i] != 0;
        hash = (hash ^ uint16_t(blank.mix[i])) * 1099511628211U;
    }
    assert(std::ranges::equal(rounded(whole), blank.mix));
    banks.hear(blank);
    ++blanks;
    if (record) {
        record->insert(record->end(), blank.mix.begin(), blank.mix.end());
    }
    // A player that the game has closed is gone at once.
    std::erase_if(voices, [&](const Voice &voice) {
        return voice.player != movie_sound() &&
               std::none_of(std::begin(streams), std::end(streams),
                            [&](const auto &stream) {
                                return stream.player == voice.player;
                            });
    });
    for (auto &stream : streams) {
        if (stream.player) {
            const bool music = stream.kind != STREAM_KIND_SOUND;
            meet(stream.player,
                 (music ? "music " : "stream sound ") +
                     std::to_string(stream.sound),
                 1, [&] { return tracks(music, stream.sound); });
        }
    }
    if (movie_player) {
        meet(movie_sound(), ngb::movie_playback().file, 2, movie_track);
    }

    std::vector<int64_t> sums(mix.size()), part(mix.size());
    std::vector<Voice *> sounding;
    for (auto &voice : voices) {
        if (voice.now.paused) {
            continue;
        }
        std::fill(part.begin(), part.end(), 0);
        voice.expected.add(voice.now.volume, voice.times, part);
        double energy = 0;
        for (size_t i = 0; i < mix.size(); ++i) {
            sums[i] += part[i];
            const double sample = std::ldexp(double(part[i]), -47);
            energy += sample * sample;
        }
        auto &heard = stretches[voice.stretch];
        ++heard.blanks;
        heard.still += voice.now.volume <= -640;
        const double level =
            10 * std::log10(energy / double(mix.size()) + 1e-99);
        heard.loudest = (std::max)(heard.loudest, level);
        sounding.push_back(&voice);
    }
    quiet += sounding.empty();

    const auto expected = rounded(sums);
    bool differs = false;
    for (size_t i = 0; i < mix.size(); i += 2) {
        if (mix[i] == expected[i] && mix[i + 1] == expected[i + 1]) {
            continue;
        }
        differs = true;
        differ(sounding, i / 2, std::span<const int16_t, 2>(&mix[i], 2),
               std::span<const int64_t, 2>(&sums[i], 2));
    }
    stray += differs && sounding.empty();
    for (auto *voice : sounding) {
        voice->expected.go_on(mix.size() / 2);
        stretches[voice->stretch].played = voice->expected.played();
    }

    // The library takes a volume and a pause at the end of this blank.
    taken.clear();
    auto take = [&](const ADX_TALK *player) {
        if (player) {
            taken[player] = {player->outvol, player->pause_flag != 0};
        }
    };
    for (const auto &stream : streams) {
        take(stream.player);
    }
    take(movie_sound());
    for (auto &voice : voices) {
        voice.now = taken.at(voice.player);
    }
}

void trace_streams()
{
    static const bool traced = std::getenv("NGB_TEST_STREAMS");
    if (!traced) {
        return;
    }
    std::string line;
    const auto add = [&](const std::string &name, const ADX_TALK *player) {
        int played, rate;
        ADXRNA_GetTime(player->rna, &played, &rate);
        line += ' ' + name + ' ' + std::to_string(player->stat) + ' ' +
                std::to_string(player->lpcnt) + ' ' + std::to_string(played);
    };
    for (int i = 0; i < SOUND_STREAMS; ++i) {
        const auto &stream = streams[i];
        if (stream.player) {
            add("slot " + std::to_string(i) + ' ' +
                    std::to_string(stream.kind) + ':' +
                    std::to_string(stream.sound),
                stream.player);
        }
    }
    if (movie_player) {
        add("movie", movie_sound());
    }
    for (int i = 0; i < SOUND_CHANNELS; ++i) {
        if (const auto *buffer = ngb::bank_buffer(channels[i].buffer)) {
            line += " channel " + std::to_string(i) + ' ' +
                    std::to_string(buffer->status()) + ' ' +
                    std::to_string(buffer->position());
        }
    }
    // A blank without any has a line too, so that the place of every other one
    // can be compared.
    std::fprintf(stderr, "Streams%s\n", line.c_str());
}

std::unique_ptr<SoundWatch> watch_run()
{
    return std::getenv("NGB_TEST_SOUND")
               ? std::make_unique<SoundWatch>(disc_track)
               : nullptr;
}

void check_run(SoundWatch &watch)
{
    watch.banks.finish();
    for (const auto &one : watch.banks.heard()) {
        std::fprintf(stderr,
                     "bank sound\tsound=%#x\tchannel=%d\tturn=%u\t"
                     "last_turn=%u\tblanks=%zu\tdue=%zu\tfiltered=%zu\t"
                     "loudest=%.1f\tside=%.1f\tend=%s\n",
                     one.sound, one.channel, one.turn, one.last_turn,
                     one.blanks, one.due, one.filtered, one.loudest, one.side,
                     one.playing ? "playing"
                     : one.ended ? "ended"
                                 : "stopped");
    }
    for (const auto &one : watch.heard()) {
        std::fprintf(stderr,
                     "stream\tname=%s\tasked=%u\tturn=%u\twaited=%u\t"
                     "blanks=%zu\tstill=%zu\tloudest=%.1f\tplayed=%zu\t"
                     "source=%zu\tloop_end=%zu\tdropped=%zu\t"
                     "overwritten=%zu\twrong=%zu\n",
                     one.name.c_str(), one.asked, one.turn, one.waited,
                     one.blanks, one.still, one.loudest, one.played, one.source,
                     one.loop_end, one.dropped, one.overwritten,
                     one.wrong.size());
        assert(one.wrong.empty() &&
               (!one.overwritten || one.overwritten == 17));
    }
    std::fprintf(stderr,
                 "mix\tblanks=%zu\tquiet=%zu\tstray=%zu\tmost_banks=%zu\t"
                 "loudest_room=%.1f\thash=%016llx\town=%016llx\tadded=%zu\n",
                 watch.blanks, watch.quiet, watch.stray, watch.banks.most,
                 watch.banks.loudest_room,
                 (unsigned long long)watch.hash, (unsigned long long)watch.own,
                 watch.added);
    assert(watch.blanks && !watch.stray);
}
