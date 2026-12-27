#include <cri_adxf.h>
#include "file/directory.h"
#include "file/install.h"
#include "file/partition.h"
#include "file/read.h"
#ifdef NGB_ARM64
#include "system/task.h"
#endif

void read_queue_cancel(void)
{
    int served_file = -1;

    for (int i = 0; i < READ_REQUESTS; i++) {
        // @hack redundant: read_queue_reset frees these slots again
        if (read_queue.requests[i].state == READ_SERVING) {
            served_file = read_queue.requests[i].file;
        } else {
            read_queue.requests[i].state = READ_FREE;
        }
    }
    // @bug memory: archive_file_request sets archive_read_current only on
    // return. during a partition load this can stop the previous request. the
    // new read can then start after load_queue_abort frees its buffer
    //
    // if the utility drive copy fails to open, archive_read_current stays at
    // -1. this closes and clears the word before archive_reads
    // (archive_request_partition) as if it were a handle
#ifdef NGB_ARM64
    // end the task before it starts that read. the read task never cancels
    // itself
    if (task_current != READ_TASK) {
        task_end(READ_TASK);
    }
    if (archive_read_current < 0) {
        served_file = -1; // no handle is open yet
    }
#endif
    if (served_file != -1 && archive_read_current < ARCHIVE_READS) {
        ADX_FS **read = &archive_reads[archive_read_current];
        if (*read) {
            ADXF_Stop(*read);
            ADXF_Close(*read);
            *read = 0;
        }
    }
    read_queue_reset();
}

void archive_file_find(int file, int *partition, int *index)
{
    *partition = -1;
    *index = file;
    short count = archive_count();
    for (int archive = 0; count > archive; archive++) {
        short file_index = archive_file_index(archive, file);
        if (file_index != -1) {
            *partition = archive;
            *index = file_index;
            return;
        }
    }
}

int archive_stays_on_disc(short archive)
{
    int listed = 0;

    for (int i = 0; archives_kept_on_disc[i] != -1; i++) {
        if (archive == archives_kept_on_disc[i]) {
            listed = 1;
            break;
        }
    }
    return listed;
}
