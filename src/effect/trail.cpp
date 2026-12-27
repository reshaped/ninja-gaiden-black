// sample weapon and character positions for trails

#include "camera/view.h"
#include "character/defeat.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/trail.h"
#include "file/loaded.h"
#include "file/pack.h"
#include "game/world.h"
#include "item/unit.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "particle/emit.h"
#include "render/mesh_pass.h"
#include "scene/scene.h"
#include "screen/buffer.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "effect/trail/values.inc"

int trail_step(Trail *trail);
int trail_sampled_step(Trail *trail);
int trail_haze_step(Trail *trail);

#ifdef NGB_ARM64
#define MODEL_FILE_MESH(file, index)                                           \
    model_file_mesh((ModelFile *)(file), (index))
#else
#define MODEL_FILE_MESH(file, index)                                           \
    ((Mesh *)pack_entry(                                                       \
        (Pack *)pack_entry((Pack *)(file), MODEL_SECTION_MESHES), (index)))
#endif

// first texture of the first mesh part
#define MESH_TEXTURE(model, index)                                             \
    (material_stage(                                                           \
         MODEL_FILE_MESH(model_file(model), (index))->parts[0].material, 0)    \
         ->texture)

static inline ModelFile *model_file(Model *model)
{
    return model->file;
}

// trail_start selects a point table by unit kind, or by the carrier's for a
// hand trail. coordinates are local to the unit or part. each pair spans the
// width of one ribbon. the _sprites and _lines tables hold single points
Vector trail_points_katana[2] = {
#include "effect/trail/trail_points_katana.inc"
};

Vector trail_points_saber[2] = {
#include "effect/trail/trail_points_saber.inc"
};

Vector trail_points_yoto[2] = {
#include "effect/trail/trail_points_yoto.inc"
};

Vector trail_points_hammer[2] = {
#include "effect/trail/trail_points_hammer.inc"
};

Vector trail_points_zanba[4] = {
#include "effect/trail/trail_points_zanba.inc"
};

Vector trail_points_koku[2] = {
#include "effect/trail/trail_points_koku.inc"
};

Vector trail_points_sm_sw[2] = {
#include "effect/trail/trail_points_sm_sw.inc"
};

Vector trail_points_boku[2] = {
#include "effect/trail/trail_points_boku.inc"
};

Vector trail_points_bokux[2] = {
#include "effect/trail/trail_points_bokux.inc"
};

Vector trail_points_amy_gun[2] = {
#include "effect/trail/trail_points_amy_gun.inc"
};

Vector trail_points_samy_gun[2] = {
#include "effect/trail/trail_points_samy_gun.inc"
};

Vector trail_points_ninjatou[2] = {
#include "effect/trail/trail_points_ninjatou.inc"
};

Vector trail_points_jyoninto[2] = {
#include "effect/trail/trail_points_jyoninto.inc"
};

Vector trail_points_kuroto[2] = {
#include "effect/trail/trail_points_kuroto.inc"
};

Vector trail_points_hammer_sprites[1] = {
#include "effect/trail/trail_points_hammer_sprites.inc"
};

Vector trail_points_zanba_sprites[1] = {
#include "effect/trail/trail_points_zanba_sprites.inc"
};

Vector trail_points_army_lines[3] = {
#include "effect/trail/trail_points_army_lines.inc"
};

Vector trail_points_m_arm_lines[2] = {
#include "effect/trail/trail_points_m_arm_lines.inc"
};

Vector trail_points_marub_sprites[3] = {
#include "effect/trail/trail_points_marub_sprites.inc"
};

Vector trail_points_whip_lines[1] = {
#include "effect/trail/trail_points_whip_lines.inc"
};

Vector trail_points_syuri[2] = {
#include "effect/trail/trail_points_syuri.inc"
};

Vector trail_points_ex_syuri[2] = {
#include "effect/trail/trail_points_ex_syuri.inc"
};

Vector trail_points_fu_syuri[2] = {
#include "effect/trail/trail_points_fu_syuri.inc"
};

Vector trail_points_kage_hand[6] = {
#include "effect/trail/trail_points_kage_hand.inc"
};

Vector trail_points_aruma[4][2] = {
#include "effect/trail/trail_points_aruma.inc"
};

Vector trail_points_s_aru[4][2] = {
#include "effect/trail/trail_points_s_aru.inc"
};

Vector trail_points_kage_other_hand[6] = {
#include "effect/trail/trail_points_kage_other_hand.inc"
};

Vector trail_points_kagex_hand[2] = {
#include "effect/trail/trail_points_kagex_hand.inc"
};

Vector trail_points_kagex_other_hand[2] = {
#include "effect/trail/trail_points_kagex_other_hand.inc"
};

Vector trail_points_s_kag_hand[2] = {
#include "effect/trail/trail_points_s_kag_hand.inc"
};

Vector trail_points_s_kag_other_hand[2] = {
#include "effect/trail/trail_points_s_kag_other_hand.inc"
};

Vector trail_points_ario_hand[2] = {
#include "effect/trail/trail_points_ario_hand.inc"
};

Vector trail_points_ario_other_hand[2] = {
#include "effect/trail/trail_points_ario_other_hand.inc"
};

Vector trail_points_sai[2] = {
#include "effect/trail/trail_points_sai.inc"
};

Vector trail_points_nchak[4] = {
#include "effect/trail/trail_points_nchak.inc"
};

Vector trail_points_rchak[4] = {
#include "effect/trail/trail_points_rchak.inc"
};

Vector trail_points_flail[4] = {
#include "effect/trail/trail_points_flail.inc"
};

Vector trail_points_sohei[2] = {
#include "effect/trail/trail_points_sohei.inc"
};

Vector trail_points_do_sw[2] = {
#include "effect/trail/trail_points_do_sw.inc"
};

Vector trail_points_sd_sw[4] = {
#include "effect/trail/trail_points_sd_sw.inc"
};

Vector trail_points_mu_sw[2] = {
#include "effect/trail/trail_points_mu_sw.inc"
};

Vector trail_points_spear[2] = {
#include "effect/trail/trail_points_spear.inc"
};

Vector trail_points_s_spr[4] = {
#include "effect/trail/trail_points_s_spr.inc"
};

Vector trail_points_ono[2] = {
#include "effect/trail/trail_points_ono.inc"
};

Vector trail_points_g_fl[2] = {
#include "effect/trail/trail_points_g_fl.inc"
};

Vector trail_points_d_ax[2] = {
#include "effect/trail/trail_points_d_ax.inc"
};

Vector trail_points_titan[2] = {
#include "effect/trail/trail_points_titan.inc"
};

Vector trail_points_whipw[2] = {
#include "effect/trail/trail_points_whipw.inc"
};

Vector trail_points_whip[6] = {
#include "effect/trail/trail_points_whip.inc"
};

Vector trail_points_rod[4] = {
#include "effect/trail/trail_points_rod.inc"
};

Vector trail_points_rod2[4] = {
#include "effect/trail/trail_points_rod2.inc"
};

Vector trail_points_rod3[4] = {
#include "effect/trail/trail_points_rod3.inc"
};

Vector trail_points_cat_hand[4] = {
#include "effect/trail/trail_points_cat_hand.inc"
};

Vector trail_points_cat_other_hand[4] = {
#include "effect/trail/trail_points_cat_other_hand.inc"
};

// cleared once trail_start stretches the point pairs
int trail_points_kage_hand_unlengthened =
    TRAIL_POINTS_KAGE_HAND_UNLENGTHENED_INITIAL;

int trail_points_kage_other_hand_unlengthened =
    TRAIL_POINTS_KAGE_OTHER_HAND_UNLENGTHENED_INITIAL;

int trail_points_kagex_hand_unlengthened =
    TRAIL_POINTS_KAGEX_HAND_UNLENGTHENED_INITIAL;

int trail_points_kagex_other_hand_unlengthened =
    TRAIL_POINTS_KAGEX_OTHER_HAND_UNLENGTHENED_INITIAL;

int trail_points_cat_hand_unlengthened =
    TRAIL_POINTS_CAT_HAND_UNLENGTHENED_INITIAL;

int trail_points_cat_other_hand_unlengthened =
    TRAIL_POINTS_CAT_OTHER_HAND_UNLENGTHENED_INITIAL;

void trails_step(void)
{
    Trail *trail = trails;
    for (int i = 0; i < TRAILS; i++, trail++) {
        if (trail->used) {
            trail_step(trail);
        }
    }
}

void trails_queue(void)
{
    Trail *trail = trails;
    for (int i = 0; i < TRAILS; i++, trail++) {
        if (trail->used && trail->unit) {
            Unit *unit = trail->unit;
            if (unit->shown == 1 && !(unit->alpha < EFFECT_ALPHA_LEAST)) {
                switch (trail->kind) {
                case TRAIL_HAZE:
                    trail_haze_queue(trail);
                    break;
                case TRAIL_BLADE:
                case TRAIL_HAND:
                case TRAIL_OTHER_HAND:
                case TRAIL_SOHEI:
                case TRAIL_BOTH_ENDS:
                case TRAIL_SECOND_PART:
                case TRAIL_FIRST_PART:
                case TRAIL_BLADE_14:
                case TRAIL_BLADE_15:
                case TRAIL_BLADE_16:
                case TRAIL_BLADE_17:
                case TRAIL_BLADE_18:
                case TRAIL_BLADE_19:
                    trail_blade_ribbon_queue(trail);
                    break;
                case TRAIL_RIBBON:
                    trail_ribbon_queue(trail);
                    break;
                case TRAIL_LINES:
                    trail_lines_queue(trail);
                    break;
                case TRAIL_SPRITES:
                    trail_sprites_queue(trail);
                    break;
                case TRAIL_BANDS:
                case TRAIL_EFFECT_BANDS:
                case TRAIL_ITEM_BANDS:
                    trail_bands_queue(trail);
                    break;
                }
            }
        }
    }
}

#define PAIR_STRETCH 1.5F // added to a pair's length, as a share of it

// move the first point of each pair away from the second
#define POINT_PAIRS_LENGTHEN(points, count)                                    \
    {                                                                          \
        for (i = 0; i < count / 2; i++) {                                      \
            Vector between;                                                    \
            vector_subtract(&between, &points[i * 2], &points[i * 2 + 1]);     \
            vector_scale(&between, &between, PAIR_STRETCH);                    \
            vector_add(&points[i * 2], &between, &points[i * 2]);              \
        }                                                                      \
    }

#define BAND_HALF_WIDTH 0.25F

Trail *trail_start(Unit *unit, unsigned short kind, unsigned short points_each,
                   void *owner)
{
    Model *model = unit->model;
    int i = 0;
    int mesh;
    Trail *trail = trails;
    for (; i < TRAILS; i++, trail++) {
        if (trail->used != 1) {
            trail_reset(trail);
            switch (kind) {
            case TRAIL_HAZE:
                if (!loaded_files[LOADED_MODEL].data) {
                    return 0;
                }
                trail->texture = screen_buffers[1].texture;
                trail->second_texture = MESH_TEXTURE(
                    (Model *)loaded_files[LOADED_MODEL].data, 0x8a);
                trail->span_points = 4;
                switch (unit->kind) {
                case ITEM_FLAIL:
                case ITEM_E_FLAIL:
                case ITEM_E_FLAIL2:
                    trail->point_table = trail_points_flail;
                    break;
                case ITEM_ROD3:
                case ITEM_E_ROD3:
                    trail->point_table = trail_points_rod3;
                    break;
                case ITEM_ROD2:
                case ITEM_E_ROD2:
                    trail->point_table = trail_points_rod2;
                    break;
                case ITEM_ROD:
                case ITEM_E_ROD:
                    trail->point_table = trail_points_rod;
                    break;
                case ITEM_ZANBA:
                case ITEM_E_ZANBA:
                case ITEM_E_ZANBA2:
                case ITEM_E_ZANBA3:
                    trail->point_table = trail_points_zanba;
                    break;
                default:
                    trail->point_table = trail_points_katana;
                    break;
                }
                break;
            case TRAIL_BLADE:
                trail->span_points = 5;
                switch (unit->kind) {
                case ITEM_SAI:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 1);
                    trail->point_table = trail_points_sai;
                    break;
                case ITEM_SPEAR:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 1);
                    trail->point_table = trail_points_spear;
                    break;
                case ITEM_DO_SW:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 2);
                    trail->point_table = trail_points_do_sw;
                    break;
                case ITEM_SD_SW:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 6);
                    trail->point_table = trail_points_sd_sw;
                    break;
                case ITEM_SM_SW:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 2);
                    trail->point_table = trail_points_sm_sw;
                    break;
                case ITEM_ONO:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 1);
                    trail->point_table = trail_points_ono;
                    trail->span_points = 10;
                    break;
                case ITEM_G_FL:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 1);
                    trail->point_table = trail_points_g_fl;
                    trail->span_points = 10;
                    break;
                case ITEM_SAMY_GUN:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = screen_buffers[1].texture;
                    trail->second_texture = MESH_TEXTURE(model, 0x1a);
                    trail->point_table = trail_points_samy_gun;
                    break;
                case ITEM_KUROTO:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = screen_buffers[1].texture;
                    trail->second_texture = MESH_TEXTURE(model, 1);
                    trail->point_table = trail_points_kuroto;
                    break;
                case ITEM_S_SPR:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 1);
                    trail->point_table = trail_points_s_spr;
                    break;
                case ITEM_KATANA:
                case ITEM_SKATA:
                case ITEM_E_KATA:
                case ITEM_E_SKATA:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = screen_buffers[1].texture;
                    trail->second_texture = MESH_TEXTURE(model, 2);
                    trail->point_table = trail_points_katana;
                    break;
                case ITEM_D_AX:
                    // @bug memory: this case dereferences model without a null
                    // check
                    trail->texture = MESH_TEXTURE(model, 1);
                    trail->point_table = trail_points_d_ax;
                    break;
                case ITEM_HAMMER:
                case ITEM_E_HAMMER:
                case ITEM_E_HAMMER2:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 0xc);
                    trail->point_table = trail_points_hammer;
                    break;
                case ITEM_ZANBA:
                case ITEM_E_ZANBA:
                case ITEM_E_ZANBA2:
                case ITEM_E_ZANBA3:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 2);
                    trail->point_table = trail_points_zanba;
                    break;
                case ITEM_SABER:
                case ITEM_SSABE:
                case ITEM_E_SABER:
                case ITEM_E_SSABE:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 2);
                    trail->point_table = trail_points_saber;
                    break;
                case ITEM_KOKU:
                case ITEM_E_KOKU:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 2);
                    trail->point_table = trail_points_koku;
                    break;
                case ITEM_BOKU:
                case ITEM_E_BOKU:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 2);
                    trail->point_table = trail_points_boku;
                    break;
                case ITEM_ROD3:
                case ITEM_E_ROD3:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 7);
                    trail->point_table = trail_points_rod3;
                    trail->span_points = 6;
                    break;
                case ITEM_ROD2:
                case ITEM_E_ROD2:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 7);
                    trail->point_table = trail_points_rod2;
                    trail->span_points = 6;
                    break;
                case ITEM_ROD:
                case ITEM_E_ROD:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 7);
                    trail->point_table = trail_points_rod;
                    trail->span_points = 6;
                    break;
                case ITEM_BOKUX:
                case ITEM_E_BOKUX:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 2);
                    trail->point_table = trail_points_bokux;
                    break;
                case ITEM_AMY_GUN:
                case ITEM_M_A_GUN:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = screen_buffers[1].texture;
                    trail->second_texture = MESH_TEXTURE(model, 0x16);
                    trail->point_table = trail_points_amy_gun;
                    break;
                case ITEM_NINJATOU:
                case ITEM_AKATOU:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = screen_buffers[1].texture;
                    trail->second_texture = MESH_TEXTURE(model, 1);
                    trail->point_table = trail_points_ninjatou;
                    break;
                case ITEM_JYONINTO:
                case ITEM_HANINTO:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = screen_buffers[1].texture;
                    trail->second_texture = MESH_TEXTURE(model, 1);
                    trail->point_table = trail_points_jyoninto;
                    break;
                case ITEM_MU_SW:
                case ITEM_GINTOU:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = screen_buffers[1].texture;
                    trail->point_table = trail_points_mu_sw;
                    break;
                case ITEM_YOTO:
                case ITEM_YOTO2:
                case ITEM_E_YOTO:
                case ITEM_E_YOTO2:
                case ITEM_YOTO_1:
                case ITEM_YOTO_3:
                    if (!model) {
                        return 0;
                    }
                    trail->texture = MESH_TEXTURE(model, 2);
                    trail->point_table = trail_points_yoto;
                    break;
                }
                // @bug logic: unsupported kinds leave the point table null.
                // trail_sample_lay would dereference it, but callers never
                // request these combinations
                break;
            case TRAIL_RIBBON: {
                if (!model) {
                    return 0;
                }
                trail->point_table = trail_points_syuri;
                trail->second_texture = screen_buffers[1].texture;
                MeshPart *parts;
                switch (unit->kind) {
                case ITEM_SYURI_02:
                    parts = MODEL_FILE_MESH(model_file(model), 1)->parts;
                    break;
                case ITEM_SYURI_03:
                    parts = MODEL_FILE_MESH(model_file(model), 2)->parts;
                    break;
                case ITEM_AY_KU:
                    trail->point_table = trail_points_ex_syuri;
                    parts = MODEL_FILE_MESH(model_file(model), 3)->parts;
                    break;
                case ITEM_SYURI:
                case ITEM_E_SYURI:
                    parts = MODEL_FILE_MESH(model_file(model), 1)->parts;
                    break;
                case ITEM_EX_SYURI:
                case ITEM_EX_SYU2:
                case ITEM_E_EX_SYU:
                    trail->point_table = trail_points_ex_syuri;
                    parts = MODEL_FILE_MESH(model_file(model), 1)->parts;
                    break;
                case ITEM_FU_SYURI:
                case ITEM_FU_SYU2:
                case ITEM_E_FU_SYU:
                    trail->point_table = trail_points_fu_syuri;
                    parts = MODEL_FILE_MESH(model_file(model), 0xc)->parts;
                    break;
                default:
                    return 0;
                }
                trail->texture = material_stage(parts->material, 0)->texture;
                trail->span_points = 3;
                break;
            }
            case TRAIL_SPRITES:
            case TRAIL_LINES:
                if (!model) {
                    return 0;
                }
                switch (unit->family) {
                case UNIT_ITEM:
                    switch (unit->kind) {
                    case ITEM_HAMMER:
                    case ITEM_E_HAMMER:
                    case ITEM_E_HAMMER2:
                        trail->point_table = trail_points_hammer_sprites;
                        trail->texture = MESH_TEXTURE(model, 0x18);
                        trail->span_points = 24;
                        break;
                    case ITEM_ZANBA:
                    case ITEM_E_ZANBA:
                    case ITEM_E_ZANBA2:
                    case ITEM_E_ZANBA3:
                        trail->point_table = trail_points_zanba_sprites;
                        trail->texture = MESH_TEXTURE(model, 0xe);
                        trail->span_points = 24;
                        break;
                    }
                    break;
                case UNIT_CHARACTER:
                    switch (unit->kind) {
                    case CHAR_M_ARM:
                        trail->point_table = trail_points_m_arm_lines;
                        trail->texture = MESH_TEXTURE(model, 0x1a);
                        trail->second_texture = MESH_TEXTURE(model, 0x1b);
                        trail->span_points = 3;
                        break;
                    case CHAR_ARMY:
                        trail->point_table = trail_points_army_lines;
                        trail->texture = MESH_TEXTURE(model, 0x1a);
                        trail->second_texture = MESH_TEXTURE(model, 0x1b);
                        trail->span_points = 3;
                        break;
                    case CHAR_TAN_K:
                        trail->point_table = trail_points_army_lines;
                        trail->texture = MESH_TEXTURE(model, 0x1d);
                        trail->second_texture = MESH_TEXTURE(model, 0x1e);
                        trail->span_points = 3;
                        break;
                    case CHAR_MARUB:
                        trail->point_table = trail_points_marub_sprites;
                        trail->texture = MESH_TEXTURE(model, 0x6b);
                        trail->second_texture = MESH_TEXTURE(model, 0x6c);
                        trail->span_points = 24;
                        break;
                    case CHAR_WHIP:
                        trail->point_table = trail_points_whip_lines;
                        trail->texture = MESH_TEXTURE(model, 0x44);
                        trail->second_texture = MESH_TEXTURE(model, 0x45);
                        trail->span_points = 3;
                        break;
                    }
                    break;
                }
                // @bug logic: as for TRAIL_BLADE, unsupported units get a null
                // point table. no caller requests one
                break;
            case TRAIL_BANDS: {
                if (!loaded_files[LOADED_MODEL].data) {
                    return 0;
                }
                trail->band_half_width = BAND_HALF_WIDTH;
                trail->point_table = &axis_y;
                TextureStage *stage = material_stage(
                    MODEL_FILE_MESH(
                        model_file((Model *)loaded_files[LOADED_MODEL].data), 0)
                        ->parts[0]
                        .material,
                    0);
                trail->texture = stage->texture;
                trail->second_texture = stage->texture;
                trail->span_points = 3;
                break;
            }
            case TRAIL_EFFECT_BANDS: {
                Effect *effect = (Effect *)owner;
                Model *effect_model = effect->model;
                if (!effect_model) {
                    return 0;
                }
                // all three effect records provide trail_width and trail_mesh
                trail->band_half_width = effect->vectors[9].x;
                trail->point_table = &axis_y;
                TextureStage *stage = material_stage(
                    MODEL_FILE_MESH(model_file(effect_model), effect->words[1])
                        ->parts[0]
                        .material,
                    0);
                trail->texture = stage->texture;
                trail->second_texture = stage->texture;
                trail->span_points = 3;
                break;
            }
            case TRAIL_SOHEI:
                if (!model) {
                    return 0;
                }
                trail->texture = MESH_TEXTURE(model, 0x1f);
                trail->point_table = trail_points_sohei;
                trail->span_points = 10;
                break;
            case TRAIL_BOTH_ENDS:
            case TRAIL_SECOND_PART:
            case TRAIL_FIRST_PART: {
                if (!model) {
                    return 0;
                }
                MeshPart *parts;
                switch (unit->kind) {
                case ITEM_RCHAK:
                    parts = MODEL_FILE_MESH(model_file(model), 0x1a)->parts;
                    trail->point_table = trail_points_rchak;
                    break;
                case ITEM_FLAIL:
                case ITEM_E_FLAIL:
                case ITEM_E_FLAIL2:
                    parts = MODEL_FILE_MESH(model_file(model), 7)->parts;
                    trail->point_table = trail_points_flail;
                    break;
                case ITEM_NCHAK:
                case ITEM_MCHAK:
                case ITEM_E_NCHAK:
                    parts = MODEL_FILE_MESH(model_file(model), 7)->parts;
                    trail->point_table = trail_points_nchak;
                    break;
                }
                // @bug uninitialized: unsupported kinds leave parts unset.
                // callers only request the kinds above
                trail->texture = material_stage(parts->material, 0)->texture;
                trail->span_points = 8;
                break;
            }
            case TRAIL_HAND:
                switch (units[unit->carrier].kind) {
                case CHAR_KAGE:
                    mesh = 0x1d;
                    trail->point_table = trail_points_kage_hand;
                    if (trail_points_kage_hand_unlengthened) {
                        POINT_PAIRS_LENGTHEN(trail_points_kage_hand,
                                             points_each)
                        trail_points_kage_hand_unlengthened = 0;
                    }
                    break;
                case CHAR_KAGEX:
                    mesh = 0x13;
                    trail->point_table = trail_points_kagex_hand;
                    if (trail_points_kagex_hand_unlengthened) {
                        POINT_PAIRS_LENGTHEN(trail_points_kagex_hand,
                                             points_each)
                        trail_points_kagex_hand_unlengthened = 0;
                    }
                    break;
                case CHAR_ARIO:
                    mesh = 0x1b;
                    trail->point_table = trail_points_ario_hand;
                    break;
                case CHAR_S_KAG:
                    mesh = 0x19;
                    trail->point_table = trail_points_s_kag_hand;
                    break;
                default:
                    // @hack redundant: both failure paths repeat the initial
                    // trail reset
                    trail_reset(trail);
                    return 0;
                }
                trail->texture = MESH_TEXTURE(units[unit->carrier].model, mesh);
                trail->span_points = 3;
                break;
            case TRAIL_OTHER_HAND:
                switch (units[unit->carrier].kind) {
                case CHAR_KAGE:
                    mesh = 0x1d;
                    trail->point_table = trail_points_kage_other_hand;
                    if (trail_points_kage_other_hand_unlengthened) {
                        POINT_PAIRS_LENGTHEN(trail_points_kage_other_hand,
                                             points_each)
                        trail_points_kage_other_hand_unlengthened = 0;
                    }
                    break;
                case CHAR_KAGEX:
                    mesh = 0x13;
                    trail->point_table = trail_points_kagex_other_hand;
                    if (trail_points_kagex_other_hand_unlengthened) {
                        POINT_PAIRS_LENGTHEN(trail_points_kagex_other_hand,
                                             points_each)
                        trail_points_kagex_other_hand_unlengthened = 0;
                    }
                    break;
                case CHAR_ARIO:
                    mesh = 0x1b;
                    trail->point_table = trail_points_ario_other_hand;
                    break;
                case CHAR_S_KAG:
                    mesh = 0x19;
                    trail->point_table = trail_points_s_kag_other_hand;
                    break;
                default:
                    trail_reset(trail);
                    return 0;
                }
                trail->texture = MESH_TEXTURE(units[unit->carrier].model, mesh);
                trail->span_points = 3;
                break;
            case TRAIL_BLADE_14:
            case TRAIL_BLADE_15:
            case TRAIL_BLADE_16:
            case TRAIL_BLADE_17: {
                int pair = kind - TRAIL_BLADE_14;
                switch (unit->kind) {
                case CHAR_ARUMA:
                case CHAR_ARUB:
                    mesh = 0x82;
                    trail->point_table = trail_points_aruma[pair];
                    break;
                case CHAR_S_ARU:
                    mesh = 0x86;
                    trail->point_table = trail_points_s_aru[pair];
                    break;
                default:
                    return 0;
                }
                trail->texture = MESH_TEXTURE(unit->model, mesh);
                trail->span_points = 3;
                break;
            }
            case TRAIL_BLADE_18:
                switch (unit->kind) {
                case CHAR_CAT:
                case CHAR_G_CAT:
                    mesh = 0x2d;
                    trail->point_table = trail_points_cat_hand;
                    trail->span_points = 3;
                    if (trail_points_cat_hand_unlengthened) {
                        POINT_PAIRS_LENGTHEN(trail_points_cat_hand, points_each)
                        trail_points_cat_hand_unlengthened = 0;
                    }
                    break;
                case CHAR_DINO:
                    mesh = 0x30;
                    trail->point_table = trail_points_d_ax;
                    trail->span_points = 5;
                    break;
                case CHAR_TITAN:
                    mesh = 0x4d;
                    trail->point_table = trail_points_titan;
                    trail->span_points = 8;
                    break;
                case CHAR_WHIPW:
                    mesh = 0x29;
                    trail->point_table = trail_points_whipw;
                    trail->span_points = 5;
                    break;
                default:
                    return 0;
                }
                trail->texture = MESH_TEXTURE(unit->model, mesh);
                break;
            case TRAIL_BLADE_19:
                switch (unit->kind) {
                case CHAR_CAT:
                case CHAR_G_CAT:
                    mesh = 0x2d;
                    trail->point_table = trail_points_cat_other_hand;
                    if (trail_points_cat_other_hand_unlengthened) {
                        POINT_PAIRS_LENGTHEN(trail_points_cat_other_hand,
                                             points_each)
                        trail_points_cat_other_hand_unlengthened = 0;
                    }
                    break;
                case CHAR_WHIP:
                    mesh = 0x35;
                    trail->point_table = trail_points_whip;
                    trail->span_points = 5;
                    break;
                default:
                    return 0;
                }
                trail->texture = MESH_TEXTURE(unit->model, mesh);
                // @bug logic: this shortens CHAR_WHIP spans from five points to
                // three
                trail->span_points = 3;
                break;
            case TRAIL_ITEM_BANDS: {
                Model *band_model;
                if (unit->family == UNIT_ITEM) {
                    Unit *carrier = item_unit_carrier_or_owner(unit);
                    if (!carrier) {
                        return 0;
                    }
                    band_model = carrier->model;
                } else {
                    band_model = unit->model;
                }
                if (!band_model) {
                    return 0;
                }
                trail->band_half_width = BAND_HALF_WIDTH;
                trail->point_table = &axis_y;
                TextureStage *stage =
                    material_stage(MODEL_FILE_MESH(model_file(band_model), 0x2e)
                                       ->parts[0]
                                       .material,
                                   0);
                trail->texture = stage->texture;
                trail->second_texture = stage->texture;
                trail->span_points = 3;
                break;
            }
            default:
                return 0;
            }
            trail->kind = kind;
            trail->unit = unit;
            trail->used = 1;
            trail->points_each = points_each;
            trail->owner = owner;
            return trail;
        }
    }
    return 0;
}

void unit_trail_texture_set(Unit *unit, unsigned short kind, int mesh)
{
    Trail *trail = unit_trail_find(unit, kind);
    if (trail && unit->model) {
        trail->texture = MESH_TEXTURE(unit->model, mesh);
    }
}

Trail *trail_find(unsigned short *index, Unit *unit, unsigned short kind,
                  void *owner, unsigned short used)
{
    int i = 0;
    Trail *trail = trails;
    for (; i < TRAILS; i++, trail++) {
        if (trail->used == used) {
            if (owner == 0) {
                if (trail->unit == unit && trail->kind == kind) {
                    *index = i;
                    return trail;
                }
            } else {
                if (trail->unit == unit && trail->kind == kind &&
                    trail->owner == owner) {
                    *index = i;
                    return trail;
                }
            }
        }
    }
    return 0;
}

void unit_trail_end(Unit *unit, unsigned short kind)
{
    int i = 0;
    Trail *trail = trails;
    for (; i < TRAILS; i++, trail++) {
        if (trail->used == 1 && trail->unit == unit && trail->kind == kind) {
            trail_reset(trail);
            return;
        }
    }
}

void unit_trails_end(Unit *unit)
{
    Trail *trail = trails;
    for (int i = 0; i < TRAILS; i++, trail++) {
        if (trail->used && trail->unit == unit) {
            trail_reset(trail);
        }
    }
}

// transform count points by matrix_current and advance both pointers
#define POINTS_TRANSFORM(to, from, count)                                      \
    for (int i = 0; i < (count); i++, (to)++, (from)++)                        \
        matrix_current_transform_point(&(to)->x, &(from)->x);

// transform both points into world space and advance both pointers. rotation
// keeps the part's orientation
#define PART_PAIR_TRANSFORM(to, from, unit, part)                              \
    for (int k = 0; k < 2; k++) {                                              \
        matrix_load_at(&(unit)->matrices[0], (unit)->position);                \
        matrix_multiply(&(unit)->matrices[UNIT_OWN_MATRICES + (part)]);        \
        matrix_copy_rotation(rotation.m, matrix_current.m);                    \
        matrix_load_at(&rotation, &(unit)->points[part].x);                    \
        matrix_current_transform_point(&(to)->x, &(from)->x);                  \
        (to)++;                                                                \
        (from)++;                                                              \
    }

// distance from the blade midpoint to either edge of the haze
#define EFFECT_SLASH_HAZE_SPREAD 0.1F

// sample the unit's current pose. return zero on failure
int trail_sample_lay(Trail *trail)
{
    if (!trail) {
        return 0;
    }
    if (trail->used != 1) {
        return 0;
    }
    if (!trail->unit) {
        return 0;
    }
    if (trail->unit->family == UNIT_NO_FAMILY) {
        return 0;
    }
    TrailSample *sample = trail_sample_take(trail);
    if (!sample) {
        return 0;
    }
    Vector *to = sample->points;
    Vector *from;
    Matrix rotation;
    // @bug memory: returning early for an unsupported unit or carrier skips the
    // pop and leaks a stack entry
    matrix_push(0);
    switch (trail->effect_kind) {
    // trail_haze_lay handles haze separately
    case EFFECT_SLASH_HAZE: {
        from = trail->point_table;
        switch (trail->unit->kind) {
        case ITEM_FLAIL:
        case ITEM_E_FLAIL:
        case ITEM_E_FLAIL2:
            from = trail->point_table;
            break;
        }
        matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
        if (trail->unit->motion_state != UNIT_MOTION_ENDED) {
            matrix_multiply(&trail->unit->matrices[UNIT_OWN_MATRICES]);
        }
        Vector ends[2];
        for (int i = 0; i < trail->points_each; i++, from++) {
            matrix_current_transform_point(&ends[i].x, &from->x);
        }
        Vector at;
        vector_blend(&at, &ends[0], &ends[1], 0.5F);
        Vector up;
        up.x = camera_matrices.view.m[1];
        up.y = camera_matrices.view.m[5];
        up.z = camera_matrices.view.m[9];
        up.w = 0.0F;
        Vector offset;
        vector_set_length(&offset, &up, EFFECT_SLASH_HAZE_SPREAD);
        vector_add(&to[0], &at, &offset);
        vector_set_length(&offset, &up, -EFFECT_SLASH_HAZE_SPREAD);
        vector_add(&to[1], &at, &offset);
        break;
    }
    case EFFECT_RIBBON_TRAIL:
        from = trail->point_table;
        matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
        if (trail->unit->kind == ITEM_FU_SYURI ||
            trail->unit->kind == ITEM_FU_SYU2 ||
            trail->unit->kind == ITEM_E_FU_SYU) {
            matrix_multiply(&trail->unit->matrices[UNIT_OWN_MATRICES + 5]);
        }
        POINTS_TRANSFORM(to, from, trail->points_each)
        break;
    case EFFECT_BLADE_TRAIL: {
        Unit *unit = trail->unit;
        from = trail->point_table;
        switch (unit->kind) {
        case ITEM_SD_SW: {
            int parts[5];
            parts[0] = 0;
            parts[1] = 1;
            parts[2] = 2;
            parts[3] = 3;
            parts[4] = 4;
            from = trail->point_table;
            for (int j = 0; j < trail->points_each / 2; j++) {
                PART_PAIR_TRANSFORM(to, from, unit, parts[j])
            }
            break;
        }
        case ITEM_SM_SW:
            matrix_load_at(&unit->matrices[0], unit->position);
            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES]);
            POINTS_TRANSFORM(to, from, trail->points_each)
            break;
        default:
            matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
            matrix_multiply(&trail->unit->matrices[UNIT_OWN_MATRICES]);
            POINTS_TRANSFORM(to, from, trail->points_each)
            break;
        }
        break;
    }
    case EFFECT_LINE_TRAIL:
    case EFFECT_SPRITE_TRAIL: {
        int part = 0;
        switch (trail->unit->family) {
        case UNIT_ITEM:
            // @hack redundant: part is already zero. trail_sampled_step only
            // sends characters through this path
            switch (trail->unit->kind) {
            case ITEM_HAMMER:
            case ITEM_E_HAMMER:
            case ITEM_E_HAMMER2:
                part = 0;
                break;
            case ITEM_ZANBA:
            case ITEM_E_ZANBA:
            case ITEM_E_ZANBA2:
            case ITEM_E_ZANBA3:
                part = 0;
                break;
            }
            break;
        case UNIT_CHARACTER:
            switch (trail->unit->kind) {
            case CHAR_MARUB:
                part = 2;
                break;
            case CHAR_TAN_K:
                part = 3;
                break;
            case CHAR_WHIP:
                part = 4;
                break;
            default:
                part = 1;
                break;
            }
            break;
        }
        from = trail->point_table;
        matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
        matrix_multiply(&trail->unit->matrices[UNIT_OWN_MATRICES + part]);
        matrix_copy_rotation(rotation.m, matrix_current.m);
        matrix_load_at(&rotation, &trail->unit->points[part].x);
        POINTS_TRANSFORM(to, from, trail->points_each)
        break;
    }
    case EFFECT_BAND_TRAIL:
        vector_copy3(to, &trail->unit->positions[0]);
        break;
    case EFFECT_BAND_TRAIL_OF_EFFECT:
        if (trail->owner) {
            vector_copy3(to, &((Effect *)trail->owner)->position);
        }
        break;
    case EFFECT_SOHEI_TRAIL:
        from = trail->point_table;
        for (int j = 0; j < trail->points_each / 2; j++) {
            matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
            matrix_multiply(&trail->unit->matrices[UNIT_OWN_MATRICES + 15]);
            for (int k = 0; k < 2; k++) {
                matrix_current_transform_point(&to->x, &from->x);
                to++;
                from++;
            }
        }
        break;
    case EFFECT_BOTH_ENDS_TRAIL:
    case EFFECT_SECOND_PART_TRAIL:
    case EFFECT_FIRST_PART_TRAIL: {
        short parts[2];
        switch (trail->unit->kind) {
        case ITEM_RCHAK:
            if (trail->effect_kind == EFFECT_BOTH_ENDS_TRAIL) {
                parts[0] = 0;
                parts[1] = 0xc;
                from = trail->point_table;
            } else if (trail->effect_kind == EFFECT_SECOND_PART_TRAIL) {
                parts[0] = 0xc;
                from = trail->point_table + 2;
            } else {
                parts[0] = 0;
                from = trail->point_table;
            }
            break;
        case ITEM_FLAIL:
        case ITEM_E_FLAIL:
        case ITEM_E_FLAIL2:
        case ITEM_NCHAK:
        case ITEM_MCHAK:
        case ITEM_E_NCHAK:
            if (trail->effect_kind == EFFECT_BOTH_ENDS_TRAIL) {
                parts[0] = 0;
                parts[1] = 1;
                from = trail->point_table;
            } else if (trail->effect_kind == EFFECT_SECOND_PART_TRAIL) {
                parts[0] = 1;
                from = trail->point_table + 2;
            } else {
                parts[0] = 0;
                from = trail->point_table;
            }
            break;
        }
        // @bug uninitialized: unsupported kinds leave parts and from unset.
        // callers only request the kinds above
        for (int j = 0; j < trail->points_each / 2; j++) {
            matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
            matrix_multiply(
                &trail->unit->matrices[UNIT_OWN_MATRICES + parts[j]]);
            for (int k = 0; k < 2; k++) {
                matrix_current_transform_point(&to->x, &from->x);
                to++;
                from++;
            }
        }
        break;
    }
    case EFFECT_HAND_TRAIL: {
        int part;
        Unit *carrier = &units[trail->unit->carrier];
        switch (carrier->kind) {
        case CHAR_KAGE:
        case CHAR_KAGEX:
        case CHAR_ARIO:
            part = 0xb;
            break;
        case CHAR_S_KAG:
            part = 0xa;
            break;
        default:
            unit_trail_end(trail->unit, TRAIL_HAND);
            return 0;
        }
        from = trail->point_table;
        for (int j = 0; j < trail->points_each / 2; j++) {
            PART_PAIR_TRANSFORM(to, from, carrier, part)
        }
        break;
    }
    case EFFECT_OTHER_HAND_TRAIL: {
        int part;
        Unit *carrier = &units[trail->unit->carrier];
        switch (carrier->kind) {
        case CHAR_KAGE:
        case CHAR_KAGEX:
        case CHAR_ARIO:
            part = 5;
            break;
        case CHAR_S_KAG:
            part = 4;
            break;
        default:
            unit_trail_end(trail->unit, TRAIL_OTHER_HAND);
            return 0;
        }
        from = trail->point_table;
        for (int j = 0; j < trail->points_each / 2; j++) {
            PART_PAIR_TRANSFORM(to, from, carrier, part)
        }
        break;
    }
    case EFFECT_BLADE_14_TRAIL: {
        int part;
        switch (trail->unit->kind) {
        case CHAR_ARUMA:
        case CHAR_ARUB:
        case CHAR_S_ARU:
            part = 0xa;
            break;
        default:
            unit_trail_end(trail->unit, TRAIL_BLADE_14);
            return 0;
        }
        from = trail->point_table;
        PART_PAIR_TRANSFORM(to, from, trail->unit, part)
        break;
    }
    case EFFECT_BLADE_15_TRAIL: {
        int part;
        switch (trail->unit->kind) {
        case CHAR_ARUMA:
        case CHAR_ARUB:
            part = 0xd;
            break;
        case CHAR_S_ARU:
            part = 0xe;
            break;
        default:
            unit_trail_end(trail->unit, TRAIL_BLADE_15);
            return 0;
        }
        from = trail->point_table;
        PART_PAIR_TRANSFORM(to, from, trail->unit, part)
        break;
    }
    case EFFECT_BLADE_16_TRAIL: {
        int part;
        switch (trail->unit->kind) {
        case CHAR_ARUMA:
        case CHAR_ARUB:
            part = 0x10;
            break;
        case CHAR_S_ARU:
            part = 0xb;
            break;
        default:
            unit_trail_end(trail->unit, TRAIL_BLADE_16);
            return 0;
        }
        from = trail->point_table;
        PART_PAIR_TRANSFORM(to, from, trail->unit, part)
        break;
    }
    case EFFECT_BLADE_17_TRAIL: {
        int part;
        switch (trail->unit->kind) {
        case CHAR_ARUMA:
        case CHAR_ARUB:
            part = 0x14;
            break;
        case CHAR_S_ARU:
            part = 0xf;
            break;
        default:
            unit_trail_end(trail->unit, TRAIL_BLADE_17);
            return 0;
        }
        from = trail->point_table;
        PART_PAIR_TRANSFORM(to, from, trail->unit, part)
        break;
    }
    case EFFECT_BLADE_18_TRAIL: {
        int part;
        switch (trail->unit->kind) {
        case CHAR_CAT:
        case CHAR_G_CAT:
            part = 0xb;
            break;
        case CHAR_DINO:
            part = 5;
            break;
        case CHAR_TITAN:
            part = 9;
            break;
        case CHAR_WHIPW:
            part = 0x10;
            break;
        default:
            unit_trail_end(trail->unit, TRAIL_BLADE_18);
            return 0;
        }
        from = trail->point_table;
        for (int j = 0; j < trail->points_each / 2; j++) {
            PART_PAIR_TRANSFORM(to, from, trail->unit, part)
        }
        break;
    }
    case EFFECT_BLADE_19_TRAIL: {
        int part;
        switch (trail->unit->kind) {
        case CHAR_CAT:
        case CHAR_G_CAT:
            part = 5;
            break;
        case CHAR_WHIP:
            part = 8;
            break;
        default:
            unit_trail_end(trail->unit, TRAIL_BLADE_19);
            return 0;
        }
        from = trail->point_table;
        for (int j = 0; j < trail->points_each / 2; j++) {
            PART_PAIR_TRANSFORM(to, from, trail->unit, part)
        }
        break;
    }
    case EFFECT_ITEM_BAND_TRAIL:
        vector_copy3(to, &trail->unit->positions[0]);
        break;
    default:
        matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
        from = trail_points_syuri;
        POINTS_TRANSFORM(to, from, trail->points_each)
        break;
    }
    matrix_pop(1);
    vector_copy(&sample->color, (const Vector *)effect_colors[trail->color]);
    return 1;
}

#define HAZE_SAMPLES 5
#define HAZE_SPACING 1.2F // from each sample to the next
#define HAZE_LEAD 3.0F // first sample leads the midpoint by this many gaps
#define HAZE_HALF_WIDTH 0.042F

// place all five samples along the last step's weapon motion, starting ahead of
// the blade and working back. each pair faces the camera
int trail_haze_lay(Trail *trail)
{
    if (!trail || trail->used != 1 || !trail->unit) {
        return 0;
    }
    matrix_stack_push();
    if (trail->effect_kind == EFFECT_SLASH_HAZE) {
        Vector *from = trail->point_table;
        short part;
        switch (trail->unit->kind) {
        case ITEM_FLAIL:
        case ITEM_E_FLAIL:
        case ITEM_E_FLAIL2:
            if (trail->unit->contacts[0].pairs[0].used) {
                part = trail->unit->contacts[0].pairs[0].own_part;
                if (part == 1) {
                    from += 2;
                }
            } else {
                part = 0;
            }
            break;
        case ITEM_ROD:
        case ITEM_ROD2:
        case ITEM_ROD3:
        case ITEM_E_ROD:
        case ITEM_E_ROD2:
        case ITEM_E_ROD3:
            if (trail->unit->contacts[0].pairs[0].used) {
                part = trail->unit->contacts[0].pairs[0].own_part;
                if (part == 0) {
                    from += 2;
                }
            } else {
                part = 1;
            }
            break;
        default:
            part = 0;
            break;
        }
        matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
        matrix_product(&matrix_current,
                       &trail->unit->matrices[UNIT_OWN_MATRICES + part],
                       &matrix_current);
        Vector ends[2];
        for (int i = 0; i < trail->points_each; i++) {
            matrix_transform_point(&matrix_current, &ends[i].x, &from->x);
            from++;
        }
        Vector at;
        vector_blend(&at, &ends[0], &ends[1], 0.5F);
        Vector along;
        vector_subtract(&along, &trail->unit->points[part],
                        &trail->unit->point_history[part].before);
        vector_normalize(&along, &along);
        Vector to_camera;
        vector_subtract(&to_camera, &camera.position,
                        &trail->unit->point_history[part].before);
        Vector side;
        vector_cross_inline(&side, &along, &to_camera);
        vector_normalize(&side, &side);
        // @hack redundant: the strip uses side alone. keep the unused up vector
        Vector up;
        vector_cross_inline(&up, &side, &along);
        vector_normalize(&up, &up);
        Vector across;
        vector_copy3(&across, &side);
        Vector back;
        vector_subtract(&back, &trail->unit->points[part],
                        &trail->unit->point_history[part].before);
        vector_set_length(&back, &back, -HAZE_SPACING);
        Vector offset;
        vector_scale(&offset, &back, -HAZE_LEAD);
        vector_add(&at, &at, &offset);
        for (int j = 0; j < HAZE_SAMPLES; j++) {
            TrailSample *sample = trail_sample_take(trail);
            if (!sample) {
                return 0;
            }
            Vector *to = sample->points;
            vector_set_length(&offset, &across, HAZE_HALF_WIDTH);
            vector_add(&to[0], &at, &offset);
            vector_set_length(&offset, &across, -HAZE_HALF_WIDTH);
            vector_add(&to[1], &at, &offset);
            vector_copy(&sample->color,
                        (const Vector *)effect_colors[trail->color]);
            sample->color.w *= 0.5F;
            vector_add(&at, &at, &back);
        }
    }
    matrix_stack_pop();
    return 1;
}

int trail_step(Trail *trail)
{
    if (trail->held == 1 || trail->life) {
        unit_used_by_effects[trail->unit - units] = 1;
        switch (trail->kind) {
        case TRAIL_BLADE:
        case TRAIL_SPRITES:
        case TRAIL_RIBBON:
        case TRAIL_HAND:
        case TRAIL_OTHER_HAND:
        case TRAIL_SOHEI:
        case TRAIL_BOTH_ENDS:
        case TRAIL_SECOND_PART:
        case TRAIL_FIRST_PART:
        case TRAIL_LINES:
        case TRAIL_BANDS:
        case TRAIL_EFFECT_BANDS:
        case TRAIL_BLADE_14:
        case TRAIL_BLADE_15:
        case TRAIL_BLADE_16:
        case TRAIL_BLADE_17:
        case TRAIL_BLADE_18:
        case TRAIL_BLADE_19:
        case TRAIL_ITEM_BANDS:
            trail_sampled_step(trail);
            break;
        case TRAIL_HAZE:
            trail_haze_step(trail);
            break;
        }
    }
    return 1;
}

// update all trails except haze. on defeat, stop sampling lines and sprites and
// free the trail after the last sample expires
int trail_sampled_step(Trail *trail)
{
    if (trail->effect_kind != EFFECT_RIBBON_TRAIL) {
        if (!trail->held) {
            if (trail->life > 0) {
                trail->life--;
            } else {
                trail->unk_6d2e = 0;
            }
        }
    } else if (!trail->held) {
        trail->life = 0;
        trail->unk_6d2e = 0;
    }
    if (trail->effect_kind == EFFECT_LINE_TRAIL ||
        trail->effect_kind == EFFECT_SPRITE_TRAIL) {
        if (unit_undefeated(trail->unit) == 1) {
            trail_sample_lay(trail);
        }
    } else {
        trail_sample_lay(trail);
    }
    // during a cutscene, expired clashes persist until scene_as_in_play is set
    if (trail->clash) {
        if (trail->clash_timer == 0) {
            if (scene_current == SCENE_NONE || scene_as_in_play == 1) {
                trail->clash = 0;
                trail->clash_timer = TRAIL_CLASH_STEPS;
            }
        } else {
            trail->clash_timer--;
        }
    }
    if (!trail->first) {
        if (unit_undefeated(trail->unit) != 1) {
            trail_reset(trail);
        }
        return 1;
    }
    TrailSample *sample = trail->first;
    while (sample) {
        sample->age++;
        TrailSample *next = sample->next;
        if (sample->age >= trail->life) {
            trail_sample_drop(trail, sample);
            trail_sample_reset(sample);
        }
        sample = next;
    }
    return 1;
}

// place the whole strip on the first step. start aging it on the next step and
// free it one step after the last sample expires
int trail_haze_step(Trail *trail)
{
    if (trail->held) {
        trail_haze_lay(trail);
        trail->held = 0;
        return 1;
    }
    if (!trail->first) {
        trail_reset(trail);
    }
    TrailSample *sample = trail->first;
    while (sample) {
        TrailSample *next = sample->next;
        sample->age++;
        if (sample->age >= HAZE_SAMPLE_LIFE) {
            trail_sample_drop(trail, sample);
            trail_sample_reset(sample);
        }
        sample = next;
    }
    return 1;
}
