#include "disc_files.h"
#include "app/session.h"
#include "disc_sound.h"
#include "archive_device.h"
#include "movie_device.h"
#include "movie_sound.h"
#include "sound_output.h"
#include "stream_buffer.h"
#include "stream_device.h"
#include "mac/audio_video.h"
#include "content/disc.h"
#include "file/loaded.h"
#include "movie/movie.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/task.h"
#include "adx/cvfs.h"
#include "adx/wxci.h"
#include <cri_adxt.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Play streams through the game's calls and the library, and compare every
// blank of the mix. First come streams that are made here, whose samples are
// known in advance, and then every music and stream sound of the disc.
namespace
{
// A wave of straight lines. It rises by the slope for half a period, falls as
// long and meets 0 at the end.
struct Wave {
    int slope;
    unsigned half;
    int at(size_t frame) const
    {
        const auto place = unsigned(frame % (2 * half));
        return slope * int(place < half ? place + 1 : 2 * half - 1 - place);
    }
};
constexpr Wave waves[] = {{40, 250}, {-25, 97}};

// A stream of 48 kHz, so that each of its frames is one of the mix.
struct Synthetic {
    unsigned channels;
    size_t frames, loop_first, loop_end;

    AdxTrack expected() const
    {
        AdxTrack track{48000, channels, {}, loop_first, loop_end};
        for (size_t frame = 0; frame < frames; ++frame) {
            for (unsigned channel = 0; channel < channels; ++channel) {
                track.samples.push_back(int16_t(waves[channel].at(frame)));
            }
        }
        return track;
    }

    // With a cutoff of 0 a sample goes on in a straight line from the two
    // before it. A difference of 1 starts the wave and one of 2 turns it.
    std::vector<uint8_t> file() const
    {
        const size_t block = 18 * channels;
        // The library goes back to a loop by whole sectors of the disc.
        size_t header = 0x40;
        while (loop_end && (header + loop_first / 32 * block) % 2048) {
            header += 2;
        }
        const size_t blocks = (frames + 31) / 32;
        std::vector<uint8_t> bytes(header + blocks * block + 32);
        auto put = [&](size_t at, size_t value, unsigned size) {
            for (unsigned i = 0; i < size; ++i) {
                bytes[at + i] = uint8_t(value >> 8 * (size - 1 - i));
            }
        };
        put(0, 0x8000, 2);
        put(2, header - 4, 2);
        put(4, 0x031204, 3);
        put(7, channels, 1);
        put(8, 48000, 4);
        put(12, frames, 4);
        put(18, 0x0300, 2);
        if (loop_end) {
            assert(!(loop_first % 32));
            put(22, 1, 2);
            put(26, 1, 2);
            put(28, loop_first, 4);
            put(32, header + loop_first / 32 * block, 4);
            put(36, loop_end, 4);
            put(40, header + (loop_end + 31) / 32 * block, 4);
        }
        std::memcpy(&bytes[header - 6], "(c)CRI", 6);
        for (size_t i = 0; i < blocks * channels; ++i) {
            const auto &wave = waves[i % channels];
            const size_t at = header + i * 18;
            put(at, size_t(std::abs(wave.slope) - 1), 2);
            for (size_t j = 0; j < 32; ++j) {
                const size_t frame = i / channels * 32 + j;
                int turn = 0;
                if (!frame) {
                    turn = 1;
                } else if (!(frame % wave.half)) {
                    turn = frame / wave.half % 2 ? -2 : 2;
                }
                if (wave.slope < 0) {
                    turn = -turn;
                }
                bytes[at + 2 + j / 2] |=
                    uint8_t((turn & 15) << (j % 2 ? 0 : 4));
            }
        }
        put(header + blocks * block, 0x8001000e, 4);
        return bytes;
    }
};

// A music member with room for every made stream.
int roomy_music()
{
    for (int music = 1; music < music_count_hook(); ++music) {
        int partition, file;
        music_places_hook(music, &partition, &file);
        const auto &archive = ngb::mounted_disc().archives()[partition];
        if (archive.members[file].sector_bytes > 500000) {
            return music;
        }
    }
    throw std::runtime_error("no music is long enough");
}

// The library opens an archive and reads the range of a member. Put the made
// stream there. The next so many reads fail.
void supply(int music, const Synthetic &made, std::shared_ptr<unsigned> failing)
{
    int partition, file;
    music_places_hook(music, &partition, &file);
    const auto member = ngb::mounted_disc().archives()[partition].members[file];
    const auto bytes = std::make_shared<std::vector<uint8_t>>(made.file());
    assert(bytes->size() <= member.sector_bytes);
    ngb::open_streams_with([=](const std::string &path) {
        auto source = ngb::mounted_stream(path);
        assert(source);
        source->read = [=](uint64_t at, size_t count) {
            if (*failing) {
                --*failing;
                throw std::runtime_error("made to fail");
            }
            assert(at >= member.offset);
            at -= member.offset;
            std::vector<std::byte> part(count);
            if (at < bytes->size()) {
                std::memcpy(part.data(), bytes->data() + at,
                            (std::min)(count, size_t(bytes->size() - at)));
            }
            return part;
        };
        return source;
    });
}

// One made stream from its start until it ends, fails or has looped four times.
struct Playing {
    std::vector<int16_t> mix;
    // The game's reading of the track's time after each blank.
    std::vector<int> times;
    SoundWatch watch;
    std::shared_ptr<unsigned> failing = std::make_shared<unsigned>();
    ADX_TALK *player;
    bool ended{};

    Playing(const Synthetic &made, int volume)
        : watch([&](bool music, int) {
              assert(music);
              return made.expected();
          })
    {
        watch.record = &mix;
        const int music = roomy_music();
        supply(music, made, failing);
        track_play(music, 0, volume);
        player = streams[0].player;
    }
    ~Playing()
    {
        tracks_release();
        assert(!ngb::stream_buffers_open());
        ngb::pass_sound_blank();
        assert(!watch.stray);
        ngb::open_streams_with(nullptr);
        ngb::pace_streams(ngb::ReadPace{0, {}});
    }
    Playing(const Playing &) = delete;
    Playing &operator=(const Playing &) = delete;

    // The step comes before each blank.
    void run(const std::function<void(unsigned)> &step = [](unsigned) {})
    {
        while (streams[0].player && player->lpcnt < 4 &&
               ADXT_GetStat(player) != ADXT_STAT_PLAYEND) {
            step(unsigned(times.size()));
            service_audio();
            streams_step();
            times.push_back(track_time_played());
            assert(times.size() < 3000);
        }
        ended = streams[0].player && ADXT_GetStat(player) == ADXT_STAT_PLAYEND;
    }
    const SoundWatch::Heard &heard() const
    {
        assert(watch.heard().size() == 1 && !watch.stray);
        return watch.heard()[0];
    }
    // The library drops a last write of less than 16 samples. Nothing else may
    // differ.
    void check_whole(const Synthetic &made) const
    {
        assert(heard().dropped == made.frames % 16);
        assert(!heard().overwritten && heard().wrong.empty());
        assert(ended && heard().played >= made.frames);
        assert(times.back() == int(made.frames * 60 / 48000));
        assert(std::is_sorted(times.begin(), times.end()));
    }
};

// The file device under the library, over a file of three sectors and a part.
// Each byte is the number of its sector.
void check_files()
{
    constexpr size_t sector = CVFS_DEFAULT_SCT_LEN, part = 100;
    int wrong = 0; // bytes too many of each read
    ngb::open_streams_with([&](const std::string &) {
        return ngb::StreamFile{
            3 * sector + part, [&](uint64_t at, size_t count) {
                std::vector<std::byte> bytes(count);
                for (size_t i = 0; i < count; ++i) {
                    bytes[i] = std::byte((at + i) / sector + 1);
                }
                bytes.resize(size_t(ptrdiff_t(count) + wrong));
                return bytes;
            }};
    });
    const auto &files = *static_cast<CvFsInterface *>(wxCiGetInterface());
    void *file = files.Open("made", nullptr, CVFS_OPEN_READ);
    alignas(4) std::byte buffer[4 * sector];
    // Read from a sector and return how the read ended.
    const auto read = [&](int from, int count) {
        std::fill(std::begin(buffer), std::end(buffer), std::byte(9));
        files.Seek(file, from, CVFS_SEEK_SET);
        assert(files.ReqRd(file, 4, buffer) == count);
        files.ExecServer();
        return files.GetStat(file);
    };
    const auto holds = [&](size_t from, size_t count, int value) {
        return std::all_of(
            buffer + from, buffer + from + count,
            [&](std::byte one) { return one == std::byte(value); });
    };
    assert(read(1, 3) == CVFS_STAT_READEND && files.Tell(file) == 4);
    assert(holds(0, sector, 2) && holds(sector, sector, 3));
    // What the last sector has beyond the file is clear.
    assert(holds(2 * sector, part, 4) &&
           holds(2 * sector + part, sector - part, 0));

    // A read that brings another number of bytes has failed, and nothing of it
    // counts.
    for (int other : {-1, 1}) {
        wrong = other;
        assert(read(1, 3) == CVFS_STAT_ERROR && files.Tell(file) == 1);
        assert(holds(0, sizeof(buffer), 9));
    }
    wrong = 0;

    // A read begins where the file was when the library asked for it.
    files.Seek(file, 1, CVFS_SEEK_SET);
    assert(files.ReqRd(file, 1, buffer) == 1);
    files.Seek(file, 0, CVFS_SEEK_SET);
    files.ExecServer();
    assert(files.GetStat(file) == CVFS_STAT_READEND && holds(0, sector, 2));
    files.Close(file);
    ngb::open_streams_with(nullptr);
}

constexpr Synthetic one_second{2, 48010, 0, 0};

void check_samples()
{
    // The mix starts when the library has decoded enough, and that waits for
    // the file and for its first read.
    const std::pair<unsigned, size_t> starts[] = {{0, 7}, {3, 8}, {9, 11}};
    for (auto [polls, blanks] : starts) {
        ngb::pace_streams(ngb::ReadPace{polls, {}});
        Playing whole(one_second, 100);
        size_t frames = 0;
        whole.run([&](unsigned blank) {
            if (blank == blanks) {
                assert(whole.watch.quiet == blanks);
                frames = whole.mix.size();
            }
        });
        whole.check_whole(one_second);
        assert(std::all_of(whole.mix.begin(), whole.mix.begin() + frames,
                           [](int sample) { return !sample; }));
        // The lines of the wave, straight from the mix.
        const auto *first = &whole.mix[frames];
        assert(first[0] == 40 && first[1] == -25);
        assert(first[2 * 249] == 10000 && first[2 * 250] == 9960);
        assert(first[2 * 499] == 0 && first[2 * 500] == 40);
        assert(first[2 * 96 + 1] == -2425 && first[2 * 97 + 1] == -2400);
    }

    // One channel goes to both sides at 0.7071 of its level.
    constexpr Synthetic single{1, 48010, 0, 0};
    Playing both(single, 100);
    both.run();
    both.check_whole(single);
    int top = 0;
    for (size_t i = 0; i < both.mix.size(); i += 2) {
        assert(both.mix[i] == both.mix[i + 1]);
        top = (std::max)(top, int(both.mix[i]));
    }
    assert(top == 7071);
}

// The loop starts at a block of the file and ends inside one. Its first frame
// follows its last without a gap, and the time counts on.
void check_loop()
{
    constexpr Synthetic loop{2, 60000, 9600, 57610};
    for (unsigned polls : {0U, 9U}) {
        ngb::pace_streams(ngb::ReadPace{polls, {}});
        Playing round(loop, 100);
        round.run();
        assert(!round.heard().dropped && !round.heard().overwritten &&
               round.heard().wrong.empty());
        assert(round.player->lpcnt == 4);
        assert(round.heard().played > 57610 + 2 * 48010);
        assert(std::is_sorted(round.times.begin(), round.times.end()));
        assert(round.times.back() > (57610 + 2 * 48010) * 60 / 48000);
    }
}

void check_volume()
{
    Playing softer(one_second, 50);
    const auto top = [&] {
        // What the last blank of the mix reached on the left.
        int most = 0;
        for (size_t i = softer.mix.size() - 1600; i < softer.mix.size();
             i += 2) {
            most = (std::max)(most, int(softer.mix[i]));
        }
        return most;
    };
    softer.run([&](unsigned blank) {
        // The game's next step passes a change on. The ring takes it at the end
        // of the blank after.
        if (blank == 30) {
            assert(top() == 5012); // 10000 at 6.0 dB down
            tracks_set_volume(10);
        } else if (blank == 40) {
            assert(top() == 1000); // 20 dB
            tracks_set_volume(0);
        } else if (blank == 50) {
            assert(top() == 0);
            tracks_set_volume(100);
        } else if (blank == 60) {
            assert(top() == 10000);
        }
    });
    softer.check_whole(one_second);
    // It played on where nobody could hear it.
    assert(softer.heard().still == 10);
}

void check_pause()
{
    size_t length;
    {
        Playing plain(one_second, 100);
        plain.run();
        length = plain.times.size();
    }
    Playing paused(one_second, 100);
    paused.run([&](unsigned blank) {
        if (blank == 30) {
            tracks_pause();
        } else if (blank == 50) {
            assert(streams[0].status == ADXT_STAT_PLAYING);
            assert(paused.times[30] == paused.times[49]);
            tracks_resume();
        }
    });
    // Nothing of it is lost.
    paused.check_whole(one_second);
    assert(paused.times.size() == length + 20);
    assert(paused.watch.quiet == 7 + 20);
}

// The game can pause a track before it plays, as it does under a movie.
void check_hold()
{
    Playing held(one_second, 100);
    tracks_pause();
    held.run([&](unsigned blank) {
        if (blank == 60) {
            assert(held.watch.quiet == 60 && !held.times.back());
            assert(streams[0].status == ADXT_STAT_PLAYING);
            tracks_resume();
        }
    });
    held.check_whole(one_second);
}

constexpr Synthetic long_one{2, 400010, 0, 0};

void check_reads()
{
    // The library reads seconds ahead. Nobody hears that a read takes three of
    // them, or that one fails once.
    for (bool fails : {false, true}) {
        Playing late(long_one, 100);
        late.run([&](unsigned blank) {
            if (blank == 40 && fails) {
                *late.failing = 1;
            } else if (blank == 40) {
                ngb::pace_streams(ngb::ReadPace{180, {}});
            }
        });
        late.check_whole(long_one);
        assert(!*late.failing);
    }
}

void check_dry_ring()
{
    // With nothing left the time stands, the player still plays, and the ring
    // goes round over its last samples until there are more.
    Playing dry(long_one, 100);
    dry.run([&](unsigned blank) {
        if (blank == 40) {
            ngb::pace_streams(ngb::ReadPace{600, {}});
        }
    });
    size_t start = 0;
    while (!dry.mix[2 * start]) {
        ++start;
    }
    constexpr size_t ring = 16384;
    // The frame of the stream that comes next, and how far the mix is behind.
    size_t next = 0, behind = 0;
    unsigned repeats = 0, resumed = 0;
    for (size_t frame = 0; next < 400000; ++frame) {
        const auto *sample = &dry.mix.at(2 * (start + frame));
        const auto from = [&](size_t late) {
            for (size_t i = 0; i < 32 && frame - late + i < 400000; ++i) {
                if (sample[2 * i] != waves[0].at(frame - late + i) ||
                    sample[2 * i + 1] != waves[1].at(frame - late + i)) {
                    return false;
                }
            }
            return true;
        };
        if (sample[0] != waves[0].at(frame - behind) ||
            sample[1] != waves[1].at(frame - behind)) {
            if (from(behind + ring)) {
                behind += ring;
                ++repeats;
            } else {
                // The ring can be up to 15 frames into the write.
                size_t missed = 0;
                while (!from(frame - next - missed)) {
                    ++missed;
                    assert(missed < 16);
                }
                behind = frame - next - missed;
                ++resumed;
            }
        }
        next = (std::max)(next, frame - behind + 1);
    }
    unsigned stood = 0;
    for (size_t i = 1; i < dry.times.size(); ++i) {
        assert(dry.times[i] >= dry.times[i - 1]);
        stood += dry.times[i] && dry.times[i] == dry.times[i - 1];
    }
    assert(repeats > 10 && resumed == 2);
    assert(stood > 100 && dry.ended);
}

// Two failures in a row end the player. The game closes it and waits.
void check_failure()
{
    Playing broken(long_one, 100);
    broken.run([&](unsigned blank) {
        if (blank == 40) {
            *broken.failing = 2;
        }
    });
    assert(!streams[0].player && track_retry_waiting && !*broken.failing);
    assert(broken.heard().wrong.empty() && !broken.ended &&
           broken.heard().played < long_one.frames);
}

// While one track loses its last samples, a wrong sample of another one is
// still wrong. The second starts later, and one sample of it is not as
// expected. That one plays under the end of the first.
void check_other_voice()
{
    ngb::pace_streams(ngb::ReadPace{0, {}});
    const int music = roomy_music();
    supply(music, one_second, std::make_shared<unsigned>());
    size_t changed = 0;
    const std::vector<SoundWatch::Heard> *heard = nullptr;
    SoundWatch watch([&](bool, int) {
        auto track = one_second.expected();
        if (!heard->empty()) {
            changed = 48005 - heard->front().played;
            track.samples[2 * changed] += 1000;
        }
        return track;
    });
    heard = &watch.heard();
    track_play(music, 0, 100);
    for (unsigned blank = 0; blank < 100; ++blank) {
        if (blank == 20) {
            track_play(music, 1, 100);
        }
        service_audio();
        streams_step();
    }
    assert(heard->size() == 2 && changed);
    assert(heard->front().wrong == std::vector<size_t>{48005});
    assert(heard->back().wrong == std::vector<size_t>{changed});
    tracks_release();
    ngb::open_streams_with(nullptr);
}

// A watch inside another one hands the blanks back.
void check_watches()
{
    SoundWatch outer(disc_track);
    {
        const SoundWatch inner(disc_track);
        ngb::pass_sound_blank();
        assert(inner.blanks == 1 && !outer.blanks);
    }
    ngb::pass_sound_blank();
    assert(outer.blanks == 1);
}

// One blank in five of the mix is a frame shorter than the others. Go on to it.
void align_blanks()
{
    size_t frames = 0;
    auto watch = ngb::listen(
        [&](const ngb::BlankSound &blank) { frames = blank.mix.size() / 2; });
    do {
        ngb::pass_sound_blank();
    } while (frames != 800);
    ngb::listen(std::move(watch));
}

// Every music and every stream sound of the disc, to its end or round its loop.
// The title comes after as many blanks as the Mac's reads take. So each stream
// starts at the same one of five blanks here, because one of the other four
// makes the library overwrite 16 frames of music 68 too.
void check_all()
{
    ngb::pace_streams(ngb::ReadPace{2, {}});
    SoundWatch watch(disc_track);
    unsigned loops = 0, longer = 0, overwritten = 0;
    for (bool music : {true, false}) {
        const int count =
            music ? music_count_hook() : stream_sound_count_hook();
        for (int number = 1; number < count; ++number) {
            align_blanks();
            if (music) {
                track_play(number, 0, 100);
            } else {
                stream_sound_start(number, 0, 100, STREAM_UNPLACED, nullptr);
                streams_step();
            }
            const size_t before = watch.heard().size();
            // It starts within a second and then has the time to play once
            // through and for the 60 blanks of a loop.
            const auto most = [&] {
                const auto &all = watch.heard();
                return all.size() == before
                           ? 60
                           : 180 + all.back().source * 60 / all.back().rate;
            };
            size_t blanks = 0;
            unsigned after = 0;
            while (streams[0].player && after < 60 &&
                   ADXT_GetStat(streams[0].player) != ADXT_STAT_PLAYEND) {
                service_audio();
                streams_step();
                // The step releases a stream sound at its end.
                after += streams[0].player && streams[0].player->lpcnt > 0;
                assert(++blanks < most());
            }
            assert(watch.heard().size() == before + 1);
            const auto &heard = watch.heard().back();
            assert(heard.name == (music ? "music " : "stream sound ") +
                                     std::to_string(number));
            assert(heard.loudest > -60 && !heard.still);
            assert(heard.wrong.empty());
            if (heard.loop_end) {
                // Not one sample of a loop differs.
                assert(after == 60 && heard.played > heard.loop_end);
                assert(!heard.dropped && !heard.overwritten);
                ++loops;
            } else {
                assert(heard.played >= heard.source);
                longer += heard.dropped > heard.source % 16 + 1;
                if (heard.overwritten) {
                    ++overwritten;
                    std::printf("%s of %zu frames has frames overwritten near "
                                "its end\n",
                                heard.name.c_str(), heard.source);
                }
                assert(!heard.overwritten || heard.overwritten == 17);
            }
            tracks_release();
            stream_sounds_release_all(0);
        }
    }
    assert(!watch.stray && !ngb::stream_buffers_open());
    assert(watch.heard().size() ==
           size_t(music_count_hook() + stream_sound_count_hook() - 2));
    std::printf("%zu streams of the disc played as an independent decoder has "
                "them, %u round a loop, %u with 16 frames overwritten near "
                "their end\n",
                watch.heard().size(), loops, overwritten);
    assert(longer == 4 && overwritten == 3);
}

// Each sound channel that a movie of the game's table can ask for, on its own.
void check_movies()
{
    std::set<std::pair<std::string, int>> known;
    unsigned blanks = 0;
    for (const auto &entry : movies) {
        for (int channel = 0; channel <= (entry.japanese_channel ? 1 : 0);
             ++channel) {
            const auto file = ngb::movie_path(
                ("d:\\movie\\" + std::string(entry.name)).c_str());
            if (!known.emplace(file, channel).second) {
                continue;
            }
            const auto &disc = ngb::mounted_disc();
            auto audio = ngb::movie::demux(
                             ngb::movie::Program(disc.file_size(file),
                                                 [&](size_t at, size_t bytes) {
                                                     return disc.read_range(
                                                         file, at, bytes);
                                                 }),
                             uint8_t(channel))
                             .audio;
            assert(!audio.empty());
            ExpectedStream expected(decode_adx(audio));
            const size_t frames = expected.source().frames();
            ngb::MovieSound sound;
            sound.start(std::move(audio));
            size_t dropped = 0;
            auto before = ngb::listen([&](const ngb::BlankSound &blank) {
                const auto mix = blank.mix;
                std::vector<int64_t> sums(mix.size());
                expected.add(sound.player()->outvol, 1, sums);
                const auto right = rounded(sums);
                for (size_t i = 0; i < mix.size(); i += 2) {
                    if (mix[i] != right[i] || mix[i + 1] != right[i + 1]) {
                        assert(expected.near_end(
                                   sound.player()->outvol, 1, i / 2,
                                   std::span<const int64_t, 2>(&sums[i], 2),
                                   std::span<const int16_t, 2>(&mix[i], 2)) ==
                               NearEnd::dropped);
                        ++dropped;
                    }
                }
                expected.go_on(mix.size() / 2);
            });
            while (ADXT_GetStat(sound.player()) != ADXT_STAT_PLAYEND) {
                service_audio();
                assert(++blanks < 1000000);
            }
            ngb::listen(std::move(before));
            assert(expected.played() >= frames && dropped <= 32);
        }
    }
    assert(!ngb::stream_buffers_open());
    std::printf("%zu sound channels of movies played as an independent decoder "
                "has them\n",
                known.size());
}
} // namespace

void check_disc_streams()
{
    // The table names each track and gives its mix bins.
    auto &disc = ngb::mounted_disc();
    auto table = disc_file(
        disc, uint16_t(DiscTables(disc).load_step_files[0][LOADED_SOUND_TABLE -
                                                           LOADED_DATA_FILE]));
    loaded_files[LOADED_SOUND_TABLE].data = table.data();
    ngb::pace_streams(ngb::ReadPace{0, {}});
    check_files();
    check_samples();
    check_loop();
    check_volume();
    check_pause();
    check_hold();
    check_reads();
    check_dry_ring();
    check_failure();
    std::puts("Made streams played as worked out, late, failed and paused");
    check_other_voice();
    check_watches();
    check_all();
    check_movies();
}
