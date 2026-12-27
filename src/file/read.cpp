#include <string.h>
#ifdef NGB_ARM64
#include "file_usage.h"
#endif
#include "file/partition.h"
#include "file/read.h"
#include "system/task.h"
#include "file/read/text.inc"

// fallback path, relative to the game root, for files missing from all archives
char *archive_file_name = ARCHIVE_FILE_NAME_TEXT;

ReadQueue read_queue;

void read_queue_serve(int index);

void read_queue_task(void)
{
    int served;

    do {
        served = 0;
        for (int i = 0; i < READ_REQUESTS; i++) {
            ReadRequest *request = &read_queue.requests[i];
            if (request->state == READ_WAITING) {
                served = 1;
                request->state = READ_SERVING;
                if (request->kind == READ_FILE) {
                    read_queue_serve(i);
                }
            }
            request->by_name = 0;
            request->kind = READ_NONE;
            request->unk_3 = 0;
            request->unk_4 = 0;
            request->file = FILE_KEY_NONE;
            request->state = READ_FREE;
            request->buffer = 0;
        }
    } while (served);
    read_queue.next = 0;
    read_queue.task_state = READ_TASK_NONE;
    task_end_current_inline();
}

void read_queue_reset(void)
{
    read_queue.task_state = READ_TASK_NONE;
    read_queue.next = 0;
    for (int i = 0; i < READ_REQUESTS; i++) {
        read_queue.requests[i].by_name = 0;
        read_queue.requests[i].kind = READ_NONE;
        read_queue.requests[i].unk_3 = 0;
        read_queue.requests[i].unk_4 = 0;
        read_queue.requests[i].file = FILE_KEY_NONE;
        read_queue.requests[i].state = READ_FREE;
        read_queue.requests[i].buffer = 0;
    }
    memset(archive_reads, 0, sizeof(archive_reads));
}

int read_queue_add(void *buffer, unsigned short file)
{
    // @hack spelling: check read_queue.next directly and fill the slot through
    // its local copy
    unsigned char next = read_queue.next;

#ifdef NGB_ARM64
    if (!buffer || (FileAddress)buffer == FILE_HEAP_NO_ROOM) {
        ngb::refuse_load(file, "no read destination");
    }
#endif
    if (read_queue.requests[read_queue.next].state != READ_FREE) {
#ifdef NGB_ARM64
        // the callers have already prepared their load records. returning
        // zero would let them take an absent read for a finished one
        ngb::refuse_load(file, "read queue full");
#else
        return 0;
#endif
    }
    if (read_queue.task_state == READ_TASK_NONE) {
        task_start(READ_TASK, read_queue_task);
        read_queue.task_state = READ_TASK_STARTED;
    }
    read_queue.requests[next].by_name = 0;
    read_queue.requests[next].kind = READ_FILE;
    read_queue.requests[next].unk_3 = 0;
    read_queue.requests[next].unk_4 = 0;
    read_queue.requests[next].file = file;
    read_queue.requests[next].state = READ_WAITING;
    read_queue.requests[next].buffer = buffer;
    next++;
    if (next >= READ_REQUESTS) {
        next = 0;
    }
    read_queue.next = next;
#ifdef NGB_ARM64
    if (ngb::file_usage) {
        ngb::file_usage->last_file = file;
        unsigned used = 0;
        for (const auto &request : read_queue.requests) {
            used += request.state != READ_FREE;
        }
        if (used > ngb::file_usage->most_reads) {
            ngb::file_usage->most_reads = used;
        }
    }
#endif
    return 1;
}

// named reads block here. archive reads yield until the transfer finishes
void read_queue_serve(int index)
{
    char *name = archive_file_name;

    if (read_queue.requests[index].by_name) {
        file_read_named(name, read_queue.requests[index].buffer);
        return;
    }
    AfsPlace place;
    archive_file_find(read_queue.requests[index].file, &place.partition,
                      &place.file);
    archive_file_request(name, read_queue.requests[index].buffer,
                         place.partition, place.file);
    do {
        task_leave(1);
    } while (archive_file_busy(archive_read_current));
}

int read_queue_status(unsigned short file)
{
    if (file == FILE_KEY_NONE) {
        if (read_queue.task_state != READ_TASK_NONE) {
            return READ_STATUS_READING;
        }
        for (int i = 0; i < READ_REQUESTS; i++) {
            if (read_queue.requests[i].state != READ_FREE) {
                return READ_STATUS_QUEUED;
            }
        }
    } else if (read_queue.task_state == READ_TASK_STARTED) {
        for (int i = 0; i < READ_REQUESTS; i++) {
            if (read_queue.requests[i].state == READ_SERVING &&
                file == read_queue.requests[i].file) {
                return READ_STATUS_READING;
            }
        }
    }
    for (int i = 0; i < READ_REQUESTS; i++) {
        if (file == read_queue.requests[i].file &&
            read_queue.requests[i].state != READ_FREE) {
            return READ_STATUS_QUEUED;
        }
    }
    return 0;
}
