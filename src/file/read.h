// the first request starts a task that reads files one at a time until the
// queue is empty
#ifndef FILE_READ_H
#define FILE_READ_H

#include "file/block.h"

#define READ_TASK 16 // the read task's index in tasks (system/task.h)

// ReadRequest.state
#define READ_WAITING 0
#define READ_SERVING 1
#define READ_FREE 0xff

// ReadQueue.task_state
#define READ_TASK_STARTED 0
#define READ_TASK_NONE 0xff

// ReadRequest.kind
#define READ_NONE 0
#define READ_FILE 4

#define READ_REQUESTS 200

struct ReadRequest {
    // use archive_file_name directly. read_queue_add always clears this flag
    unsigned char by_name;
    unsigned char kind; // READ_NONE or READ_FILE
    unsigned char state; // READ_WAITING, READ_SERVING or READ_FREE
    // both fields stay zero
    unsigned char unk_3;
    unsigned short unk_4;
    unsigned short file; // its id in the directory
    void *buffer;
};

struct ReadQueue {
    unsigned char task_state; // READ_TASK_STARTED or READ_TASK_NONE
    unsigned char next; // the request that read_queue_add fills next
    char pad_2[2];
    ReadRequest requests[READ_REQUESTS];
};

extern ReadQueue read_queue;

// discard all requests and zero archive_reads without closing any handles
void read_queue_reset(void);
// reserve space for whole 0x800-byte sectors. return 1 on success. a busy next
// slot returns 0 on Xbox and stops the session on arm64. files missing from all
// archives fall back to archive_file_name
int read_queue_add(void *buffer, unsigned short file);
#define READ_STATUS_READING 1
#define READ_STATUS_QUEUED 2
// return the file's status or 0 if absent. FILE_KEY_NONE queries the entire
// queue, where READ_STATUS_READING means the task is running
int read_queue_status(unsigned short file);
inline int read_queue_status_inline(unsigned short file)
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
                read_queue.requests[i].file == file) {
                return READ_STATUS_READING;
            }
        }
    }
    for (int i = 0; i < READ_REQUESTS; i++) {
        if (read_queue.requests[i].file == file &&
            read_queue.requests[i].state != READ_FREE) {
            return READ_STATUS_QUEUED;
        }
    }
    return 0;
}
// clear the queue and stop the current archive read. while a partition loads,
// or after another caller starts a read, the current slot can belong to a
// different request. on the xbox the original read can still write to its
// buffer, and with archive_read_current at -1 the cancel treats the previous
// partition number as a handle
void read_queue_cancel(void);
// return the first matching archive and its local file index. on a miss set
// *partition to -1 and leave the original file id in *index
void archive_file_find(int file, int *partition, int *index);

#endif
