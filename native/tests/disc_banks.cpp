#include "disc_files.h"
#include "disc_clips.h"
#include "content/disc.h"
#include "content/pack.h"
#include "file/directory.h"
#include "file/load.h"
#include "pack_bindings.h"
#include "sound/bank.h"
#include "sound/channel.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <stdexcept>

void check_disc_banks(const ngb::content::Disc &disc)
{
    assert(DirectSoundCreate(nullptr, &dsound, nullptr) == DS_OK);
    DirectSoundUseFullHRTF();
    // As the game does. A bin starts out with a step of headroom, which halves
    // it.
    for (DWORD bin = DSMIXBIN_FRONT_LEFT; bin <= DSMIXBIN_I3DL2; ++bin) {
        IDirectSound_SetMixBinHeadroom(dsound, bin, 0);
    }
    size_t mixed{};
    unsigned banks{}, mono{}, stereo{}, loops{}, extras{}, missing{};
    auto &files = disc.directory().files;
    for (unsigned id = 0; id < files.size(); ++id) {
        if (!files[id].size || files[id].kind != FILE_SOUND_BANK) {
            continue;
        }
        auto bytes = disc_file(disc, id);
        ngb::content::Record file(bytes, "sound bank");
        Load load{};
        load.file = id;
        load.start = FileAddress(bytes.data());
        load.end = load.start + bytes.size();
        load.size = bytes.size();
        try {
            assert(load_relocate(&load) == 10);
        } catch (const std::exception &error) {
            throw std::runtime_error("bank " + std::to_string(id) + " " +
                                     error.what());
        }
        ++banks;
        auto *bank = reinterpret_cast<SoundBank *>(bytes.data());
        assert(bank->count == file.u32(0) && bank->count <= 256);
        for (unsigned i = 0; i < bank->count; ++i) {
            auto key = file.u32(4 + i * 4);
            if (!key) {
                assert(!sound_extra(bank, i));
                ++missing;
                continue;
            }
            auto at = key & ~SOUND_HAS_EXTRA;
            auto record = file.tail(at);
            auto *head = reinterpret_cast<SoundHeader *>(bytes.data() + at);
            auto &format = head->format;
            assert(head->size == (record.u32(0) & 0xffffff) &&
                   head->mix_bins == record.u8(3));
            assert(format.wFormatTag == record.u16(4) &&
                   format.nChannels == record.u16(6));
            assert(format.nSamplesPerSec == record.u32(8) &&
                   format.nAvgBytesPerSec == record.u32(12));
            assert(format.nBlockAlign == record.u16(16) &&
                   head->samples_per_block == record.u16(22));
            assert(head->loop_start == record.u32(24) &&
                   head->loop_end == record.u32(28));
            mono += format.nChannels == 1;
            stereo += format.nChannels == 2;
            loops += head->loop_start != 0;
            auto *extra = sound_extra(bank, i);
            assert(bool(extra) == bool(key & SOUND_HAS_EXTRA));
            if (extra) {
                ++extras;
                assert(reinterpret_cast<std::byte *>(extra) ==
                       bytes.data() + at + 32);
                assert(extra->filter == short(record.u16(46)));
            }
            auto *data = extra ? reinterpret_cast<std::byte *>(extra + 1)
                               : reinterpret_cast<std::byte *>(head + 1);
            assert(data ==
                   record.slice(extra ? 48 : 32, head->size).bytes().data());
        }
        mixed += check_bank_sounds(bank);
    }
    assert(banks && mono && stereo && extras && mono + stereo > extras &&
           loops && missing);
    std::printf(
        "Sound banks=%u mono=%u stereo=%u loops=%u extra=%u absent=%u\n"
        "Each sounded as an independent decoder says, over %zu frames\n",
        banks, mono, stereo, loops, extras, missing, mixed);

    auto broken = disc_file(disc, COMMON_BANK_FILE);
    auto *bank = reinterpret_cast<SoundBank *>(broken.data());
    unsigned i = 0;
    while (i < bank->count && !bank->offsets[i]) {
        ++i;
    }
    assert(i < bank->count);
    auto &key = bank->offsets[i];
    auto *row = reinterpret_cast<SoundHeader *>(broken.data() +
                                                (key & ~SOUND_HAS_EXTRA));
    auto rejects = [&]() {
        try {
            ngb::validate_sound_bank(broken.data(), broken.size());
        } catch (const std::runtime_error &) {
            return true;
        }
        return false;
    };
    auto saved = *row;
    row->samples_per_block = 0;
    assert(rejects());
    *row = saved;
    row->loop_start = row->loop_end = 64;
    assert(rejects());
    *row = saved;
    row->size = 0xffffff;
    assert(rejects());
    *row = saved;
    key = broken.size();
    assert(rejects());
}
