// two frames let the next map load alongside the current one
#ifndef MAP_FRAME_H
#define MAP_FRAME_H
#include "map/map.h"
#include "math/matrix.h"

#define MAP_FRAMES 2
// release unused blocks before loading. this range spans four times the map
// file buffer and extends past its end
#define MAP_FILE_RELEASE_SIZE 0x276000

struct MapFrame {
    // transform relative to the other frame or the latest rebase
    Matrix place;
    Matrix to_world; // from the map's space
    Matrix from_world; // to_world's inverse
    // transforms before rebasing. use to_world_kept to place the other frame
    Matrix to_world_kept;
    Matrix from_world_kept;
};

extern MapFrame map_frames[MAP_FRAMES];
#ifdef __cplusplus
extern "C" {
#endif
// active frame, 0 or 1
extern unsigned char map_frame_current;
#ifdef __cplusplus
}
#endif
// MAP_NONE for empty frames and loads in progress
extern unsigned short map_frame_maps[MAP_FRAMES];

// align the destination with the source at their join. without a join, use the
// same origin. a link to the same map clears the frame
void map_frame_place_between(unsigned short from, unsigned short to,
                             unsigned char frame);
// apply a map-space transform to the whole world across both frames. volumes,
// stream areas, link boxes, pieces and units move together. PIECE_SCALED_STILL
// geometry still draws at its old position
void map_frame_rebase(const Matrix *place);
// reset all transforms to identity
void map_frame_clear(unsigned char frame);
// release every heap block, swap frames and load map_current. the caller
// assigns the returned file to map_file. blocks the calling task
struct MapFile *map_frame_flip_load(void);

#endif
