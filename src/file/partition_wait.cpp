#include "file/partition.h"
#include "system/task.h"

// the ADXF_PTINFO and the file table of whichever partition was opened last
char partition_info_buffer[0x720];

void partition_open_wait(int partition, const char *path)
{
    partitions.partitions[partition] = (ADXF_PTINFO *)partition_info_buffer;
    partition_set_path(partition, path);
    while (partitions_load_status != PARTITIONS_LOAD_IDLE) {
        task_leave(1);
    }
}
