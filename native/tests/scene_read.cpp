#include "scene_read.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cri_adxf.h>
#include "event/event.h"
#include "file_usage.h"
#include "file/directory.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/partition.h"
#include "file/read.h"
#include "game/play.h"
#include "game/pads.h"
#include "save/system_save.h"
#include "map/map.h"
#include "map/suspend.h"
#include "render/draw_queue.h"
#include "render/quad.h"
#include "scene/scene.h"

extern unsigned int button_bits[BUTTON_SLOTS];
extern QuadDraw screen_rect_draw;
namespace
{
constexpr int play_slot = 4;
alignas(4096) unsigned char destination[LOADED_SCENE_FILES_SIZE];
FileEntry files[16];
short file_id;
ArchiveEntry entry;
FileDirectory directory;
ADXF_PTINFO partition;
ADX_FS handle;
unsigned char sector[ADXF_DEF_SCT_SIZE];
int opens, reads, polls, closes;
bool held_from_reset;
PlayPad &sample()
{
    return play_pads[player_pads[0]];
}
} // namespace

ADX_FS *ADXF_OpenAfs(int part, int file)
{
    assert(task_current == READ_TASK && part == 0 && file == 0);
    assert(!opens && !reads);
    ++opens;
    return &handle;
}

int ADXF_GetFsizeSct(ADX_FS *file)
{
    assert(file == &handle && opens == 1);
    return 1;
}

int ADXF_ReadNw(ADX_FS *file, int count, void *buffer)
{
    assert(file == &handle && count == 1 && buffer == destination);
    assert(!reads && !polls);
    ++reads;
    return ADXF_ERR_OK;
}

int ADXF_GetStat(ADX_FS *file)
{
    assert(task_current == READ_TASK && file == &handle && reads == 1);
    ++polls;
    if (polls < 3) {
        return ADXF_STAT_READING;
    }
    assert(polls == 3);
    std::memcpy(destination, sector, sizeof(sector));
    return ADXF_STAT_READEND;
}

void ADXF_Close(ADX_FS *file)
{
    assert(file == &handle && polls == 3 && !closes);
    ++closes;
}

void check_file_capacity(const void *script, int bytes)
{
    // Leave a valid, stale scene at the destination. Publishing it by mistake
    // prevents the later successful bind at the same address.
    assert(bytes <= FILE_BLOCK_ALIGN);
    std::memcpy(destination, script, bytes);
    const auto start = reinterpret_cast<FileAddress>(destination);
    const auto end = start + sizeof(destination);
    auto *original = loaded_directory->directory;
    FileEntry contents[3]{};
    contents[1].size = contents[2].size = bytes;
    contents[1].kind = contents[2].kind = FILE_SCENE;
    FileDirectory test{};
    test.files = contents;
    loaded_directory->directory = &test;
    ngb::FileUsage usage{};
    ngb::file_usage = &usage;
    read_queue_reset();
    load_queue_abort();
    auto refused = [&](auto operation, const char *reason) {
        unsigned before = usage.refused;
        try {
            operation();
            assert(false);
        } catch (const std::runtime_error &error) {
            assert(error.what() == std::string("file 2: ") + reason);
            assert(usage.last_file == 2 && usage.refused == before + 1);
        }
    };
    auto fill = [](int count) {
        for (int i = 0; i < count; ++i) {
            assert(read_queue_add(destination, 0));
        }
    };
    auto cancel = [] {
        assert(load_queue.requests[0].state == LOAD_QUEUED);
        assert(!read_queue_status(2));
        load_queue_abort();
        assert(!read_queue_status(FILE_KEY_NONE) && !load_queue_busy());
        for (auto &record : load_records) {
            assert(record.state == LOAD_RECORD_FREE);
        }
    };

    // Anchor a gap for the normally unused placed-file handler.
    auto *low = loaded_files[LOADED_HEAP_LOW].data;
    auto *high = loaded_files[LOADED_HEAP_HIGH].data;
    loaded_files[LOADED_HEAP_LOW].data = destination;
    loaded_files[LOADED_HEAP_HIGH].data = destination + sizeof(destination);
    auto &anchor = file_blocks[0];
    file_block_reset(&anchor);
    anchor.used = anchor.kept = 1;
    anchor.start = end - FILE_BLOCK_ALIGN;
    anchor.end = end;
    anchor.owner = 1;
    for (auto kind : {LOAD_FILE, LOAD_FILE_PLACED}) {
        fill(READ_REQUESTS);
        assert(usage.most_reads == READ_REQUESTS && !read_queue.next);
        assert(load_queue_file(2, start, end));
        load_queue.requests[0].kind = kind;
        load_queue.requests[0].owner = 1;
        refused(load_queue_run, "read queue full");
        assert(load_current.start == start && !file_blocks[1].used);
        cancel();
    }
    file_block_reset(&anchor);
    loaded_files[LOADED_HEAP_LOW].data = low;
    loaded_files[LOADED_HEAP_HIGH].data = high;

    // The next free slot takes only the first file, then cancel the batch.
    fill(READ_REQUESTS);
    read_queue.requests[0].state = READ_FREE;
    assert(file_list_add(&load_list, 1, 0));
    assert(file_list_add(&load_list, 2, 0));
    assert(load_queue_list_at(start, end));
    refused(load_queue_run, "read queue full");
    assert(read_queue.next == 1 && read_queue.requests[0].file == 1);
    assert(read_queue.requests[1].file == 0 && !file_blocks[0].used);
    cancel();

    Load load{};
    load.active = 1;
    load.file = 2;
    load.size = FILE_BLOCK_ALIGN;
    load.start = start;
    load.end = start + load.size;
    for (int i = 0; i < FILE_BLOCKS; ++i) {
        assert(file_block_add(&load));
    }
    assert(usage.most_blocks == FILE_BLOCKS);
    refused([&] { file_block_add(&load); }, "file block table full");
    auto relocate = [&] { return load_relocate(&load); };
    refused(relocate, "no file blocks for relocation");
    file_block_reset(&file_blocks[0]);
    load.trail_size = FILE_PAGE_ALIGN;
    refused(relocate, "no file blocks for relocation");
    load.trail_size = 0;
    assert(relocate() == 1 && file_block_add(&load));
    file_block_release(&file_blocks[0]);
    for (auto &block : file_blocks) {
        file_block_reset(&block);
    }
    ngb::file_usage = nullptr;
    loaded_directory->directory = original;
}

void mount_test_archive(unsigned short file, const void *script, size_t length,
                        bool held_at_reset)
{
    opens = reads = polls = closes = 0;
    assert(length <= sizeof(sector) && file < 16);
    std::memset(sector, 0, sizeof(sector));
    std::memcpy(sector, script, length);
    std::memset(destination, 0, sizeof(destination));
    file_id = file;
    entry.files = &file_id;
    entry.count = 1;
    std::strcpy(entry.name, "test");
    files[file].size = static_cast<int>(length);
    files[file].kind = FILE_SCENE;
    directory.files = files;
    directory.archives = &entry;
    directory.archive_count = 1;
    loaded_directory->directory = &directory;
    archive_name_hook = archive_name;
    std::strcpy(partition.fname, "D:\\test.afs");
    partitions.partitions[0] = &partition;
    partitions.states[0] = PARTITION_FROM_DISC;
    auto &place = loaded_files[LOADED_SCENE_FILES];
    place.data = destination;
    place.end =
        reinterpret_cast<FileAddress>(destination + sizeof(destination));
    read_queue_reset();
    draw_queue_reset();
    task_start(LOAD_QUEUE_TASK, load_queue_task);
    assert(play_tasks[0].function == hold_tasks[0].function);
    // These slots normally come from task tables extracted from the XBE.
    play_tasks[0].task = hold_tasks[0].task = play_slot;
    assert(play_tasks[0].function == play_task);
    held_from_reset = held_at_reset;
    button_bits[0] = PAD_A;
    button_bits[1] = PAD_B;
    system_save.button_actions[0] = PAD_ACTION_JUMP;
    system_save.button_actions[1] = PAD_ACTION_GUARD;
    pads[player_pads[0]].held = held_at_reset ? PAD_A : 0;
    task_start(play_slot, play_tasks[0].function);
}

void wait_for_scene_read(bool menu)
{
    auto &request = load_queue.requests[0];
    assert(load_queue.tail == 1 && request.kind == RELOAD_RANGE);
    assert(request.start == reinterpret_cast<FileAddress>(destination));
    assert(request.end == request.start + sizeof(destination));
    assert(request.state == LOAD_RUNNING && reads == 1 && !polls);
    assert(read_queue_status(file_id) == READ_STATUS_READING);
    assert(play_hold == PLAY_TASKS_HELD && world_paused);
    assert(sample().history_count == 0 && load_cover_active && !play_step_ran);
    auto cover = draw_queue_roots[DRAW_GROUP_FRAME][DRAW_LAST];
    assert(cover && cover->item.argument ==
                        reinterpret_cast<DrawArgument>(&screen_rect_draw));
    if (menu) {
        menus_out = 1;
        play_menu_out = 1;
    }
    pads[player_pads[0]].held = PAD_A;
    int turns = 0;
    while (load_queue_busy_inline()) {
        assert(turns++ < 10);
        assert(scene_pending == 0 && !scene_is_playing());
        assert(events[2].spent_steps == 0 && sample().history_count == 0);
        assert(task_state(play_slot) & TASK_STATE_HELD);
        assert(load_queue.tail == 1 && load_cover_active);
        draw_queue_reset();
        tasks_run();
    }
    assert(opens == 1 && reads == 1 && polls == 3 && closes == 1);
    assert(scene_pending == 0 && !scene_is_playing() &&
           sample().history_count == 0);
    FileAddress start, end;
    int size = file_range_kept(file_id, &start, &end);
    assert(size == sizeof(sector) && start == request.start);
    assert(end == start + sizeof(sector) && !task_state(READ_TASK));
    draw_queue_reset();
    tasks_run();
    assert(!load_cover_active && scene_current == 0 &&
           scene_pending == SCENE_NONE);
    assert(play_hold == PLAY_TASKS_RUNNING && play_step_ran);
    if (menu) {
        assert(sample().history_count == 0 && world_paused &&
               (task_state(play_slot) & TASK_STATE_HELD));
        assert(scene_state == SCENE_RUNNING && !scene_clock);
        tasks_run();
        assert(sample().history_count == 0 && !scene_clock && world_paused);
        play_menu_out = 0;
        menus_out = 0;
        tasks_run();
    }
    assert(!world_paused && sample().history_count == 1 &&
           scene_state == SCENE_WAITING);
    const auto &pad = sample();
    assert(pad.held == PAD_A && pad.pressed == (held_from_reset ? 0 : PAD_A));
    assert(pad.held_steps[PAD_KEY_JUMP] == 1);
    assert(pad.queue.tail == (held_from_reset ? 0 : 1));
    assert(held_from_reset || pad.queue.events[0].key == PAD_KEY_JUMP);
}

void check_scene_input(bool finished)
{
    const auto &pad = sample();
    assert(pad.held_before == PAD_A);
    assert(pad.held == (finished ? PAD_A | PAD_B : PAD_A));
    assert(pad.pressed == (finished ? PAD_B : 0));
    assert(pad.held_steps[PAD_KEY_JUMP] == pad.history_count);
    auto presses = held_from_reset ? 0 : 1;
    assert(pad.queue.tail == presses + finished);
    if (finished) {
        assert(pad.queue.events[presses].key == PAD_KEY_GUARD);
        assert(pad.held_steps[PAD_KEY_GUARD] == 1);
        std::printf("play input held at reset=%d jump presses=%d held steps=%u "
                    "first guard=%u\n",
                    held_from_reset, presses, pad.held_steps[PAD_KEY_JUMP],
                    pad.held_steps[PAD_KEY_GUARD]);
    }
}

void unmount_test_archive()
{
    task_end(LOAD_QUEUE_TASK);
    task_end(play_slot);
    pads[player_pads[0]].held = 0;
    partitions.partitions[0] = nullptr;
    partitions.states[0] = 0;
    for (auto &block : file_blocks) {
        file_block_release(&block);
    }
    loaded_directory->directory = nullptr;
    draw_queue_reset();
}
