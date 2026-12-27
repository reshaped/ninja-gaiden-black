// handlers for each piece kind, and the code that runs every piece of the
// stages in use

#include "camera/view.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "stage/piece.h"
#include "stage/piece/beam.h"
#include "stage/piece/bend.h"
#include "stage/piece/billboard.h"
#include "stage/piece/bubbles.h"
#include "stage/piece/facing.h"
#include "stage/piece/fade.h"
#include "stage/piece/flakes.h"
#include "stage/piece/flare.h"
#include "stage/piece/flock.h"
#include "stage/piece/fog_thin.h"
#include "stage/piece/fs01.h"
#include "stage/piece/glare.h"
#include "stage/piece/glow.h"
#include "stage/piece/levels.h"
#include "stage/piece/motion.h"
#include "stage/piece/ocp2.h"
#include "stage/piece/ripples.h"
#include "stage/piece/scroll.h"
#include "stage/piece/shown.h"
#include "stage/piece/signal.h"
#include "stage/piece/slide.h"
#include "stage/piece/stencil.h"
#include "stage/piece/store.h"
#include "stage/piece/tint.h"
#include "stage/piece/watch.h"
#include "stage/piece/wave.h"
#include "stage/piece/weather.h"
#include "stage/stage.h"

// one of the kinds that a PIECE_GROUP piece runs as
struct PieceGroupMember {
    unsigned char kind; // a PieceKind
    void *data;
};
// a PIECE_GROUP piece's data. until relocated is set, members and each member's
// data are offsets from map_file_base
struct PieceGroup {
    int relocated;
    unsigned int count;
    PieceGroupMember *members;
};
#ifdef NGB_ARM64
extern constexpr ngb::PackedRecord<PieceGroupMember, 1>
    piece_group_member_record = {8, {{4, offsetof(PieceGroupMember, data), 4}}};
extern constexpr ngb::PackedRecord<PieceGroup, 1> piece_group_record = {
    12, {{8, offsetof(PieceGroup, members), 8, 4}}};
#endif

void piece_group_step(StagePiece *pieces, int stage_index, int index);

static void piece_handler_none(StagePiece *pieces, int stage_index, int index)
{
}

PieceHandler piece_handlers[PIECE_KINDS] = {
    piece_store,
    piece_handler_none,
    piece_store_tilted,
    piece_store_after_switch,
    piece_store_unless_switch,
    piece_store_billboard_upright,
    piece_store_flicker,
    piece_bob_step,
    (PieceHandler)piece_spin_step,
    piece_glow_upright_step,
    piece_glow_facing_step,
    piece_store_if_used,
    piece_handler_none,
    piece_handler_none,
    piece_store_if_used,
    piece_handler_none,
    piece_turn_x_step,
    piece_bend_start,
    piece_bend_step,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_level_by_player_distance,
    piece_handler_none,
    piece_handler_none,
    piece_points_level,
    piece_handler_none,
    piece_handler_none,
    (PieceHandler)piece_axis_quad_step,
    piece_handler_none,
    piece_handler_none,
    (PieceHandler)piece_facing_flare_step,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_handler_none,
    piece_billboard_held_270,
    piece_billboard_held_180,
    piece_billboard_held_0,
    piece_billboard_held_180_tilted,
    piece_billboard_held_0_tilted,
    piece_stencil_mark,
    piece_handler_none,
    piece_handler_none,
    piece_stencil_masked,
    piece_handler_none,
    piece_handler_none,
    piece_flare_start,
    piece_flare_step,
    piece_flare_place,
    piece_flare_place_raised,
    piece_flare_facing,
    piece_beam_start,
    piece_beam_step,
    piece_beam_side_start,
    piece_beam_side_step,
    piece_beam_glow_start,
    piece_beam_glow_step,
    piece_store_toward_camera,
    (PieceHandler)piece_flock_start,
    (PieceHandler)piece_flock_step,
    piece_store_z_bias,
    (PieceHandler)piece_flakes_start,
    (PieceHandler)piece_flakes_step,
    piece_billboard_upright_start,
    piece_billboard_upright,
    piece_billboard_start,
    piece_billboard,
    piece_store_billboard,
    (PieceHandler)piece_texture_cycle_step,
    piece_store_tinted,
    piece_wave_step,
    piece_ripples_start,
    (PieceHandler)piece_ripples_step,
    piece_store_spin,
    piece_handler_none,
    piece_handler_none,
    piece_turning_start,
    piece_turning_step,
    piece_turning_reset,
    (PieceHandler)piece_ribbon_step,
    piece_handler_none,
    piece_handler_none,
    piece_billboard_held_90,
    piece_store_hidden_in_box_62,
    piece_store_alpha,
    piece_store_by_pyramid,
    piece_billboard_by_pyramid_in_move_b,
    piece_water_start,
    piece_water_step,
    piece_billboard_at_pyramid_point,
    piece_store_hidden_in_box_69,
    (PieceHandler)piece_streak_box_start,
    (PieceHandler)piece_streak_box_step,
    (PieceHandler)piece_streaks_start,
    (PieceHandler)piece_streaks_step,
    (PieceHandler)piece_fall_set_start,
    (PieceHandler)piece_fall_set_step,
    (PieceHandler)piece_camera_fall_start,
    (PieceHandler)piece_camera_fall_step,
    piece_store_every_step,
    piece_store_every_step,
    piece_handler_none,
    piece_handler_none,
    piece_lightning_start,
    piece_lightning_step,
    piece_store_stretch_78,
    piece_store_stretch_79,
    piece_store_stretch_7a,
    piece_store_stretch_7b,
    piece_store_stretch_7c,
    piece_store_stretch_7d,
    piece_store_stretch_7e,
    piece_store_stretch_7f,
    (PieceHandler)piece_store_outside_boxes,
    (PieceHandler)piece_store_unless_player_tlna,
    piece_boxes_start,
    piece_boxes_step,
    piece_handler_none,
    (PieceHandler)piece_glare_start,
    (PieceHandler)piece_glare_step,
    piece_table_fog_start,
    piece_table_fog_step,
    (PieceHandler)piece_camera_sway_start,
    (PieceHandler)piece_camera_sway_step,
    piece_store_transparent,
    (PieceHandler)piece_fs01_start,
    (PieceHandler)piece_fs01_step,
    piece_glow_sized_step,
    piece_glow_sized_step,
    piece_store_scaled,
    piece_handler_none,
    (PieceHandler)piece_camera_fog_start,
    piece_camera_fog_step,
    (PieceHandler)piece_watch_start,
    (PieceHandler)piece_watch_step,
    (PieceHandler)piece_bubbles_start,
    (PieceHandler)piece_bubbles_step,
    piece_store_hidden,
    piece_store_shown,
    piece_store_hidden_once,
    piece_store_shown_once,
    piece_fade_out,
    piece_store_by_pyramid_in_move_b,
    piece_store_unless_pyramid_in_move_b,
    (PieceHandler)piece_scroll_start,
    (PieceHandler)piece_scroll_step,
    piece_spans_start,
    piece_spans_step,
    piece_flare_unless_aruma_start,
    piece_flare_unless_aruma,
    piece_flare_facing_unless_aruma,
    piece_height_fade_start,
    piece_height_fade_step,
    (PieceHandler)piece_store_by_signals,
    piece_slide_start,
    piece_slide_step,
    piece_fog_thin,
    (PieceHandler)piece_glow_mode_start,
    (PieceHandler)piece_glow_mode_step,
    (PieceHandler)piece_glow_start,
    (PieceHandler)piece_glow_step,
    (PieceHandler)piece_signal_drift_step,
    (PieceHandler)piece_store_unless_mesh_shown,
    (PieceHandler)piece_ocp2_start,
    (PieceHandler)piece_ocp2_step,
    piece_store_until_pyramid_moved,
    (PieceHandler)piece_store_unless_scenes_3c_3f,
    piece_water_until_either_start,
    piece_water_until_either_step,
    piece_water_until_second_start,
    piece_water_until_second_step,
    piece_water_while_either_start,
    piece_water_while_either_step,
    piece_water_while_second_start,
    piece_water_while_second_step,
    piece_water_moved_start,
    piece_water_moved_step,
    piece_water_moved_second_start,
    piece_water_moved_second_step,
    (PieceHandler)piece_scroll_by_pyramid_start,
    (PieceHandler)piece_scroll_by_pyramid_step,
    (PieceHandler)piece_start_materials,
    (PieceHandler)piece_start_scaled,
    (PieceHandler)piece_glow_mode_start_unstored,
    (PieceHandler)piece_kind_switch,
    piece_store_pulse,
    piece_chapter_range_start,
    piece_chapter_range_step,
    piece_store_unless_s_aru,
    piece_wobble_start,
    piece_wobble_step,
    piece_beam_cull,
    (PieceHandler)piece_sway_start,
    (PieceHandler)piece_sway_step,
    piece_turn_start,
    piece_turn_step,
    piece_line_fade_start,
    piece_line_fade_step,
    piece_fog_change_start,
    piece_fog_change_step,
    piece_group_step,
};

Matrix piece_matrices[STAGES * STAGE_PIECES];

float piece_alphas[STAGES * STAGE_PIECES];

void piece_group_step(StagePiece *pieces, int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    StagePiece *piece = &pieces[index];
#ifdef NGB_ARM64
    piece->group =
        ngb::bind_record<piece_group_record>((Pack *)map_file, piece->data);
#endif
    PieceGroup *group = piece->group;
    if (!group->relocated) {
        group->members =
            (PieceGroupMember *)((char *)group->members + map_file_base());
#ifdef NGB_ARM64
        group->members = ngb::bind_record<piece_group_member_record>(
            (Pack *)map_file, group->members, group->count);
#endif
        for (unsigned int i = 0; i < group->count; i++) {
            group->members[i].data =
                (char *)group->members[i].data + map_file_base();
        }
        group->relocated = 1;
    }
    // save the updated kind and data for each member
    for (unsigned int i = 0; i < group->count; i++) {
        piece->kind = group->members[i].kind;
        piece->data = group->members[i].data;
        if (((Stage *)pieces)->used == 1) {
            piece_handlers[piece->kind](pieces, stage_index, index);
        }
        group->members[i].kind = piece->kind;
        group->members[i].data = piece->data;
    }
    piece->data = group;
    piece->kind = PIECE_GROUP;
}

void camera_facing_matrix(Matrix *to)
{
    matrix_copy_inline(&matrix_current, &matrix_base);
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    matrix_copy_inline(to, &matrix_current);
}

void camera_facing_matrix_tilted(Matrix *to, int tilt, int turn)
{
    int pitch = tilt >= camera.angle_x ? tilt : camera.angle_x;
    matrix_copy_inline(&matrix_current, &matrix_base);
    matrix_rotate_x(pitch);
    matrix_rotate_y(camera.angle_y + turn);
    matrix_copy_inline(to, &matrix_current);
}

void piece_matrices_reset(void)
{
    matrix_push_base();
    for (int stage_index = 0; stage_index < STAGES; stage_index++) {
        for (int i = 0; i < STAGE_PIECES; i++) {
            matrix_copy_inline(&piece_matrices[stage_index * STAGE_PIECES + i],
                               &matrix_current);
            piece_alphas[stage_index * STAGE_PIECES + i] = 1.0F;
        }
    }
    matrix_pop(1);
}

void pieces_run(void)
{
    for (int stage_index = 0; stage_index < STAGES; stage_index++) {
        Stage *stage = &stages[stage_index];
        if (stage->used == 1) {
            for (int index = 0; index < stage->count; index++) {
                piece_handlers[stage->pieces[index].kind](stage->pieces,
                                                          stage_index, index);
            }
        }
    }
}
