#pragma once
#include "packed_record.h"
#include <cstddef>
#include <type_traits>

struct Pack;
struct ObjectRulesHead;
struct Swarm;
struct FlockState;
struct Ocp2Request;
struct Glare;
struct CameraBoxes;
struct AxisBox;
struct CameraScriptProgram;
struct CameraPathPoint;
struct ModelCameraSection;

namespace ngb
{
// The block owns the writable payload. Store widened directories separately
// until its release. Only the game thread can publish or use a directory.
void bind_map(Pack *pack, int bytes);
// The word an event's scan has reached. It must still be in the map file.
unsigned int *map_event_word(Pack *pack, unsigned int event,
                             unsigned int *word);
int *map_event_list(Pack *pack, std::size_t offset, int words, int stride);
void bind_scene(Pack *pack, int bytes);
void release_pack(Pack *pack);
AxisBox *room_bounds(Pack *pack, unsigned short room);
void resolve_sections(Pack *pack, unsigned int **out);
void *scene_part(Pack *pack, unsigned short key);
FlockState *bind_flock(Pack *file, const void *data);
Glare *bind_glare(Pack *file, const void *data);
CameraBoxes *bind_boxes(Pack *file, const void *data);
Ocp2Request *bind_ocp2(Pack *file, const void *data);
// A stage piece can store pointers in its packed record. Return the native copy
// that every piece naming the record shares. A repeat through either address
// must have the same layout and count.
void *widen_record(Pack *file, const void *data, const PackedLayout &layout,
                   unsigned count);
template <const auto &Layout>
auto *bind_record(Pack *file, const void *data, unsigned count = 1)
{
    using Record = std::remove_reference_t<decltype(Layout)>;
    static_assert(Layout.fits(), "a pointer is not where the file has it");
    return static_cast<typename Record::Native *>(
        widen_record(file, data, Layout.layout(), count));
}
// Stop at a record of a kind that no map on the disc has and nothing widens.
[[noreturn]] void refuse_record(Pack *file, const void *data, const char *kind);
void validate_sound_bank(const void *file, int bytes);
void bind_object(Pack *file, int bytes);
void release_object(Pack *file);
char *object_move(Pack *file, unsigned short move);
ObjectRulesHead *object_rules(Pack *file, char *&entry);
Swarm *object_swarm(Pack *file, int offset);
void bind_unit(Pack *file, int bytes);
ModelCameraSection *unit_camera(Pack *file);
void release_unit(Pack *file);
void bind_camera(void *block, int bytes);
void release_camera(void *block);
CameraScriptProgram *camera_program(void *block);
CameraPathPoint *camera_path(void *block, unsigned index, unsigned count);
} // namespace ngb
