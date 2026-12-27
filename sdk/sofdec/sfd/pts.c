// the optional timestamp ring maps packet offsets to presentation times. no
// handle receives one in this build

#include <string.h>
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"

// advance n entries in the ring, wrapping at capacity
static int sfd_pts_step(int index, int n, int capacity)
{
    if (index + n < capacity) {
        return index + n;
    }
    return index + n - capacity;
}

#define PTS_ALIGNMENT 8

static void sfd_pts_init(SfdPtsQueue *queue, unsigned char *buffer, int size)
{
    unsigned char *entries =
        (unsigned char *)(((unsigned int)buffer + PTS_ALIGNMENT - 1) &
                          ~(PTS_ALIGNMENT - 1));
    size -= entries - buffer;
    memset(entries, 0, size);
    queue->entries = (SfdPtsEntry *)entries;
    queue->capacity = size / (int)sizeof(SfdPtsEntry);
    queue->count = 0;
    queue->put = 0;
    queue->take = 0;
}

// set *full to the ring's final state. return -1 if the ring was already full
// and the entry couldn't be stored, otherwise 0
static int sfd_pts_put(SfdPtsQueue *queue, SfdPtsEntry *entry, int *full)
{
    int put;
    if (queue->count == queue->capacity) {
        *full = 1;
        return -1;
    }
    // @hack spelling: advance a local index and store it in queue->put after
    // incrementing the count
    put = queue->put;
    queue->entries[put] = *entry;
    put = sfd_pts_step(put, 1, queue->capacity);
    queue->count++;
    queue->put = put;
    *full = queue->count >= queue->capacity;
    return 0;
}

// return the number of entries before the packet containing data, or -1 if none
// match. a packet can wrap from start + size back to start
static int sfd_pts_find(SfdPtsQueue *queue, unsigned char *data,
                        unsigned char *start, unsigned int size)
{
    unsigned char *end = start + size;
    int capacity = queue->capacity;
    int index = queue->take;
    int n;
    for (n = 0; n < queue->count; n++) {
        SfdPtsEntry *entry = &queue->entries[index];
        unsigned char *from = entry->data;
        unsigned char *to = from + entry->size;
        if (to <= end) {
            if (from <= data && data < to) {
                return n;
            }
        } else {
            if (from <= data && data < end) {
                return n;
            }
            if (start <= data && data < to - size) {
                return n;
            }
        }
        index = sfd_pts_step(index, 1, capacity);
    }
    return -1;
}

int sfd_pts_is_filled(SfdHandle *sfd, int stream)
{
    SfdPtsQueue *queue = &sfd->streams[stream].data.sj.pts;
    if (queue->entries == 0) {
        return 0;
    }
    return queue->count >= queue->capacity;
}

#define SFD_ERR_PTS_SET_BUFFER ((int)0xff000165)

int sfd_pts_set_buffer(SfdHandle *sfd, unsigned char *buffer, int size)
{
    if (buffer == 0 || size <= 0) {
        return 0;
    }
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_PTS_SET_BUFFER);
    }
    sfd_pts_init(&sfd->streams[SFD_STREAM_VIDEO].data.sj.pts, buffer, size);
    return 0;
}

#define SFD_ERR_PTS_FULL ((int)0xff000421)

int sfd_pts_add(SfdHandle *sfd, int stream, SfdPtsEntry *entry, int *full)
{
    SfdPtsQueue *queue;
    *full = 0;
    if (entry->time < 0) {
        return 0;
    }
    queue = &sfd->streams[stream].data.sj.pts;
    if (queue->entries != 0 && sfd_pts_put(queue, entry, full) == -1) {
        return SFLIB_SetErr(sfd, SFD_ERR_PTS_FULL);
    }
    return 0;
}

static void sfd_pts_take(SfdPtsQueue *queue, unsigned char *data,
                         unsigned char *start, unsigned int size,
                         SfdPtsEntry *found)
{
    int count = queue->count;
    int take;
    int n;
    if (count == 0) {
        return;
    }
    n = sfd_pts_find(queue, data, start, size);
    if (n == -1) {
        return;
    }
    take = queue->take;
    take = sfd_pts_step(take, n, queue->capacity);
    queue->take = take;
    queue->count = count - n;
    *found = queue->entries[queue->take];
}

int sfd_pts_get(SfdHandle *sfd, int stream, unsigned char *data,
                SfdPtsEntry *found)
{
    SfdStreamSj *sj = &sfd->streams[stream].data.sj;
    SfdPtsQueue *queue;
    unsigned char *start;
    unsigned int size;
    found->time = SFD_NO_STAMP;
    queue = &sj->pts;
    // @hack spelling: start and size are read before the queue->entries test.
    // both reads could move below it
    start = sj->supply.data;
    size = sj->supply.size;
    if (queue->entries == 0) {
        return 0;
    }
    if (data >= start + size) {
        data -= size;
    }
    sfd_pts_take(queue, data, start, size, found);
    return 0;
}
