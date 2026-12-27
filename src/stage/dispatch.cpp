// stage handlers by id, the task and calls that reach them, and the signals

#include <stddef.h>
#include "game/play.h"
#include "scene/scene.h"
#include "shadow/receiver.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/piece/scroll.h"
#include "stage/set/boff.h"
#include "stage/set/cave.h"
#include "stage/set/church.h"
#include "stage/set/hell.h"
#include "stage/set/hori.h"
#include "stage/set/makai.h"
#include "stage/set/pyramid.h"
#include "stage/set/rail.h"
#include "stage/set/ssato.h"
#include "stage/set/stadium.h"
#include "stage/set/suiro.h"
#include "stage/set/tailon_a.h"
#include "stage/set/tailon_b.h"
#include "stage/set/tomb.h"
#include "stage/set/tower.h"
#include "stage/set/yasiki.h"
#include "stage/set/zeppelin.h"
#include "stage/stage.h"
#include "system/task.h"

// initial value of StageMessage.steps, also restored on STAGE_LEAVE
#define STEPS_NONE (-1)
#define STEPS_MOST 0x3fffffff

void stage_dispatch_reset(StageMessage *message);
void stage_dispatch_update(StageMessage *message);
void stage_dispatch_step(StageMessage *message);
void stage_dispatch_after_step(StageMessage *message);
void stage_handlers_fill(void);
int stage_id_handler_none(StageMessage *message);
int stage_handler_none(Stage *stage, StageMessage *message);
int stage_file_handler_none(ModelFile *file, StageMessage *message);
int stage_handler_one(Stage *stage, StageMessage *message);

static inline bool stage_id_is_in_use(unsigned short id)
{
    for (int i = 0; i < STAGES; i++) {
        if (stages[i].used && stages[i].id == id) {
            return true;
        }
    }
    return false;
}

StageHandlers stage_handlers[STAGE_IDS] = {
    {NULL, NULL, NULL, NULL, stage_handler_none, NULL, NULL, NULL, NULL, NULL,
     NULL},
    {NULL, NULL, NULL, NULL, stage_handler_none, NULL, NULL, NULL, NULL, NULL,
     NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, stage_handler_none, NULL, NULL, makai_01_step, NULL,
     makai_01_draw, NULL, (StageHandler)makai_01_start,
     (StageHandler)makai_01_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)suiro_00_step, NULL, NULL, NULL,
     suiro_00_start, (StageHandler)suiro_00_end, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_none, NULL, NULL, NULL,
     suiro_01_start, (StageHandler)suiro_01_end, NULL},
    {NULL, NULL, NULL, NULL, suiro_02_step, NULL, NULL, NULL, suiro_02_start,
     (StageHandler)suiro_02_end, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_none, NULL, NULL, NULL,
     suiro_03_start, (StageHandler)suiro_03_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)hori_dock_step, NULL, NULL, NULL,
     suiro_04_start, (StageHandler)suiro_04_end, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_none, NULL, NULL, NULL,
     (StageHandler)suiro_05_start, (StageHandler)suiro_05_end, NULL},
    {NULL, stage_handler_none, NULL, NULL, (StageHandler)suiro_10_step, NULL,
     NULL, NULL, (StageHandler)suiro_10_start, (StageHandler)suiro_10_end,
     NULL},
    {NULL, stage_handler_none, NULL, NULL, (StageHandler)suiro_10_step, NULL,
     NULL, NULL, (StageHandler)suiro_10_start, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_none, NULL, NULL, NULL,
     suiro_21_start, (StageHandler)suiro_21_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, yasiki_00_step,
     NULL, NULL, NULL, (StageHandler)yasiki_00_start,
     (StageHandler)zeppelin_rules_nodes_end, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, NULL, NULL,
     stage_handler_none, NULL, (StageHandler)yasiki_01_start,
     (StageHandler)yasiki_nodes_end, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, NULL, NULL,
     stage_handler_none, NULL, (StageHandler)yasiki_02_start,
     (StageHandler)yasiki_02_end, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, NULL, NULL,
     (StageHandler)yasiki_03_draw, NULL, (StageHandler)yasiki_03_start,
     (StageHandler)yasiki_02_end, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL,
     stage_handler_none, NULL, NULL, NULL, (StageHandler)yasiki_04_start,
     (StageHandler)yasiki_rules_end, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, NULL, NULL,
     NULL, NULL, NULL, NULL, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, NULL, NULL,
     yasiki_06_draw, NULL, (StageHandler)yasiki_06_start,
     (StageHandler)yasiki_06_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, yasiki_99_step, NULL, NULL, NULL, yasiki_99_start,
     yasiki_99_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL,
     rail_start, rail_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL,
     rail_start, rail_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL,
     rail_start, rail_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, stage_handler_none, NULL,
     (StageHandler)yasiki_02_start, (StageHandler)yasiki_02_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, stage_handler_none, NULL,
     (StageHandler)yasiki_02_start, (StageHandler)yasiki_02_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, stage_handler_none, NULL,
     (StageHandler)yasiki_02_start, (StageHandler)yasiki_02_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {NULL, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL, rail_start,
     rail_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, church_01_step,
     NULL, stage_handler_none, NULL, (StageHandler)church_01_start,
     (StageHandler)yasiki_rules_end, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, church_02_step,
     NULL, stage_handler_none, NULL, (StageHandler)church_02_start,
     (StageHandler)yasiki_rules_end, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)zeppelin_01_step, NULL, NULL, NULL,
     (StageHandler)zeppelin_01_start, (StageHandler)ssato_nodes_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)zeppelin_02_step, NULL, NULL, NULL,
     (StageHandler)zeppelin_02_start, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)zeppelin_04_step, NULL, NULL, NULL,
     (StageHandler)zeppelin_04_start, (StageHandler)yasiki_nodes_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)zeppelin_05_step, NULL, NULL, NULL,
     (StageHandler)zeppelin_05_start, (StageHandler)zeppelin_05_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)zeppelin_06_step, NULL, NULL, NULL,
     (StageHandler)zeppelin_06_start, stage_handler_one, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)zeppelin_07_step, NULL, NULL, NULL,
     (StageHandler)zeppelin_07_start, (StageHandler)zeppelin_rules_nodes_end,
     NULL},
    {NULL, NULL, NULL, NULL, zeppelin_99_step, NULL, NULL, NULL,
     (StageHandler)zeppelin_99_start, stage_handler_one, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {stage_id_handler_none, NULL, NULL, tailon_b_step, NULL, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, cave_step, NULL, cave_draw, NULL, cave_start,
     cave_end, NULL},
    {NULL, NULL, NULL, NULL, cave_step, NULL, cave_draw, NULL, cave_start,
     cave_end, NULL},
    {NULL, NULL, NULL, NULL, cave_step, NULL, cave_draw, NULL, cave_start,
     cave_end, NULL},
    {NULL, NULL, NULL, NULL, cave_step, NULL, cave_draw, NULL, cave_start,
     cave_end, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_one, NULL, NULL, NULL,
     (StageHandler)ssato_01_start, (StageHandler)ssato_rules_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)ssato_02_step, NULL, NULL, NULL,
     stage_handler_one, (StageHandler)ssato_02_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)ssato_03_step, NULL, NULL, NULL,
     (StageHandler)ssato_03_start, (StageHandler)ssato_03_end, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_one, NULL, NULL, NULL,
     stage_handler_one, stage_handler_one, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)ssato_05_step, NULL, NULL, NULL,
     ssato_05_start, (StageHandler)ssato_05_end, NULL},
    {NULL, NULL, NULL, NULL, ssato_99_step, NULL, NULL, NULL,
     (StageHandler)ssato_99_start, (StageHandler)ssato_99_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, boff_step, NULL,
     stage_handler_none, boff_loaded, boff_start, boff_end, boff_released},
    {stage_id_handler_none, NULL, NULL, NULL, boff_step, NULL,
     stage_handler_none, boff_loaded, boff_start, boff_end, boff_released},
    {stage_id_handler_none, NULL, NULL, NULL, boff_step, NULL,
     stage_handler_none, boff_loaded, boff_start, boff_end, boff_released},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_none, NULL, NULL, NULL,
     (StageHandler)hori_01_start, stage_handler_none, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_none, NULL, NULL, NULL,
     (StageHandler)hori_02_start, stage_handler_none, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_none, NULL, NULL, NULL,
     (StageHandler)hori_03_start, stage_handler_none, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)hori_dock_step, NULL, NULL, NULL,
     hori_04_start, (StageHandler)hori_04_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, hori_99_step, NULL, NULL, NULL, hori_99_start,
     (StageHandler)hori_99_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, (StageHandler)pyramid_step, NULL,
     (StageHandler)pyramid_draw, NULL, (StageHandler)pyramid_start,
     (StageHandler)church_nodes_rules_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, stadium_step, NULL, stadium_draw,
     NULL, stadium_start, stadium_end, NULL},
    {stage_id_handler_none, stage_handler_none, NULL, NULL, tower_step, NULL,
     tower_draw, NULL, tower_start, tower_end, NULL},
    {stage_id_handler_none, stage_handler_none, NULL, NULL, makai_11_step, NULL,
     makai_11_draw, NULL, (StageHandler)makai_11_start,
     (StageHandler)makai_11_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL,
     rail_start, rail_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL,
     rail_start, rail_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, rail_step, NULL, rail_draw, NULL,
     rail_start, rail_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, stage_handler_none, NULL, NULL, makai_21_step, NULL,
     (StageHandler)makai_21_draw, NULL, makai_21_start, makai_21_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {NULL, NULL, NULL, NULL, cave_step, NULL, cave_draw, NULL, cave_start,
     cave_end, NULL},
    {NULL, NULL, NULL, NULL, cave_step, NULL, cave_draw, NULL, cave_start,
     cave_end, NULL},
    {NULL, NULL, NULL, NULL, cave_step, NULL, cave_draw, NULL, cave_start,
     cave_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, stadium_step, NULL, stadium_draw,
     NULL, stadium_start, stadium_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, (StageHandler)rm_boff_02_step,
     NULL, (StageHandler)rm_boff_02_draw, NULL, (StageHandler)rm_boff_02_start,
     (StageHandler)rm_boff_02_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, stadium_step, NULL, stadium_draw,
     NULL, stadium_start, stadium_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)rm_hori_01_step, NULL, NULL, NULL,
     (StageHandler)rm_hori_01_start, (StageHandler)yasiki_nodes_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, (StageHandler)rm_rail_01_step,
     NULL, (StageHandler)rm_rail_01_draw, NULL, (StageHandler)rm_rail_01_start,
     (StageHandler)rm_rail_01_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, NULL, NULL,
     (StageHandler)rm_tailon_a_02_draw, NULL, (StageHandler)suiro_10_start,
     (StageHandler)rm_tailon_a_02_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, (StageHandler)rm_tailon_a_03_step,
     NULL, (StageHandler)rm_tailon_a_03_draw, NULL,
     (StageHandler)rm_tailon_a_03_start, (StageHandler)rm_tailon_a_03_end,
     NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, NULL, NULL,
     rm_tailon_b_01_draw, NULL, rm_tailon_b_01_start,
     (StageHandler)yasiki_nodes_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
     (StageHandler)rm_yasiki_01_start, NULL, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)rm_yasiki_02_step, NULL, NULL, NULL,
     NULL, stage_handler_none, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, NULL, NULL,
     rm_yasiki_03_draw, NULL, (StageHandler)suiro_10_start,
     (StageHandler)rm_yasiki_03_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, NULL, NULL,
     (StageHandler)church_04_draw, NULL, (StageHandler)church_04_start,
     (StageHandler)church_04_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, stage_handler_none, NULL, NULL, tower_step, NULL,
     tower_draw, NULL, tower_start, tower_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)boff_05_step, NULL, NULL, NULL,
     (StageHandler)boff_05_start, (StageHandler)boff_05_end, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL,
     (StageHandler)church_03_step, NULL, church_03_draw, NULL,
     (StageHandler)church_03_start, (StageHandler)church_nodes_rules_end, NULL},
    {(StageIdHandler)church_node_slots_reset, NULL, NULL, NULL, NULL, NULL,
     (StageHandler)church_05_draw, NULL, (StageHandler)church_05_start,
     (StageHandler)church_nodes_rules_end, NULL},
    {NULL, NULL, NULL, NULL, (StageHandler)church_06_step, NULL, NULL, NULL,
     NULL, NULL, NULL},
    {stage_id_handler_none, stage_handler_none, NULL, NULL, makai_22_step, NULL,
     makai_22_draw, NULL, makai_22_start, makai_22_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_a_step, NULL,
     tailon_a_draw, NULL, tailon_a_start, tailon_a_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {tomb_reset, NULL, NULL, NULL, tomb_step, NULL, tomb_draw, NULL, tomb_start,
     tomb_end, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_one, NULL, NULL, NULL,
     stage_handler_one, stage_handler_one, NULL},
    {NULL, NULL, NULL, NULL, stage_handler_one, NULL, NULL, NULL,
     (StageHandler)ssato_13_start, (StageHandler)ssato_rules_end, NULL},
    {NULL, NULL, NULL, (StageHandler)ssato_14_update, NULL, NULL, NULL, NULL,
     stage_handler_one, (StageHandler)ssato_nodes_end, NULL},
    {NULL, NULL, NULL, NULL, ssato_98_step, NULL, NULL, NULL,
     (StageHandler)ssato_98_start, (StageHandler)ssato_98_end, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {stage_id_handler_none, NULL, NULL, NULL, tailon_b_step, NULL,
     tailon_b_draw, NULL, tailon_b_start, tailon_b_end, NULL},
    {NULL, NULL, NULL, NULL, hell_step, NULL, NULL, NULL,
     (StageHandler)hell_start, (StageHandler)hell_end, NULL},
};

bool stage_handlers_filled = false;

StageMessage stage_message;

static inline void stage_message_end_call(StageMessage *message)
{
    message->id = stage_id_count();
    message->index = STAGE_NONE;
    message->call = STAGE_NO_CALL;
}

void stage_dispatch_task(void)
{
    stage_dispatch_reset(&stage_message);
    for (;;) {
        task_leave(1);
        stage_dispatch_update(&stage_message);
        stage_dispatch_step(&stage_message);
        stage_dispatch_after_step(&stage_message);
    }
}

void stage_dispatch_reset(StageMessage *message)
{
    stage_handlers_fill();
    unsigned int i = 0;
    unsigned char *runs_before = message->runs_before;
    int *steps = message->steps;
    while (i < stage_id_count()) {
        message->runs[i++] = 0;
        *steps = STEPS_NONE;
        *runs_before++ = 0;
        steps++;
    }
    stage_message_end_call(message);
    StageHandlers *handlers = stage_handlers;
    for (i = 0; i < stage_id_count(); i++, handlers++) {
        message->id = i;
        message->index = STAGE_NONE;
        message->call = STAGE_RESET;
        handlers->reset(message);
    }
    stage_message_end_call(message);
    for (i = 0; i < STAGE_SIGNALS; i++) {
        message->signals[i].id = stage_id_count();
        message->signals[i].steps = 0;
        message->signals[i].raised = 0;
    }
    for (i = 0; i < SCROLL_SLOTS; i++) {
        scroll_slots[i].used = 0;
    }
}

void stage_dispatch_update(StageMessage *message)
{
    unsigned int i;
    for (i = 0; i < stage_id_count(); i++) {
        message->runs_before[i] = message->runs[i];
    }
    for (i = 0; i < stage_id_count(); i++) {
        message->runs[i] = 0;
    }
    Stage *stage = stages;
    for (i = 0; i < STAGES; i++, stage++) {
        if (!stage->used) {
            // free slots have ID 0, so each one resets steps[0]
            stage_message.steps[stage->id] = STEPS_NONE;
            continue;
        }
        if (stage_id_count() <= stage->id) {
            continue;
        }
        if (!stage_message.runs[stage->id]) {
            if (!world_paused) {
                stage_message.steps[stage->id]++;
            }
            stage_message.steps[stage->id] =
                stage_message.steps[stage->id] > STEPS_MOST
                    ? STEPS_MOST
                    : stage_message.steps[stage->id];
            stage_message.steps[stage->id] =
                stage_message.steps[stage->id] < 0
                    ? 0
                    : stage_message.steps[stage->id];
        }
        message->id = stage->id;
        message->index = i;
        if (!message->runs_before[stage->id]) {
            message->call = STAGE_ENTER;
            stage_handlers[stage->id].enter(stage, message);
        }
        message->call = STAGE_UPDATE;
        stage_handlers[stage->id].update(stage, message);
        stage_message.runs[stage->id]++;
    }
    stage_message_end_call(message);
    i = 0;
    do {
        // @hack type: this comparison reads the signed signal ID as unsigned
        if ((unsigned short)message->signals[i].id != stage_id_count() &&
            !world_paused) {
            message->signals[i].steps++;
        }
        i++;
    } while (i < STAGE_SIGNALS);
}

void stage_dispatch_step(StageMessage *message)
{
    for (unsigned int i = 0; i < stage_id_count(); i++) {
        message->runs[i] = 0;
    }
    for (unsigned int i = 0; i < STAGES; i++) {
        if (stages[i].used) {
            stage_blocks_each(stage_block_step, &stages[i]);
        }
    }
    Stage *stage = stages;
    for (unsigned int i = 0; i < STAGES; i++, stage++) {
        if (stage->used && stage_id_count() > stage->id) {
            message->id = stage->id;
            message->index = i;
            message->call = STAGE_STEP;
            stage_handlers[stage->id].step(stage, message);
            stage_message.runs[stage->id]++;
        }
    }
    stage_message_end_call(message);
}

void stage_dispatch_after_step(StageMessage *message)
{
    Stage *stage = stages;
    for (int i = 0; i < STAGES; i++, stage++) {
        if (stage->used && stage_id_count() > stage->id) {
            message->id = stage->id;
            message->index = i;
            message->call = STAGE_AFTER_STEP;
            stage_handlers[stage->id].after_step(message);
            if (message->runs_before[stage->id] > 0 &&
                !stage_message.runs[stage->id]) {
                message->call = STAGE_LEAVE;
                stage_handlers[stage->id].leave(message);
                stage_message.steps[stage->id] = STEPS_NONE;
            }
        }
    }
    stage_message_end_call(message);
}

void stage_dispatch_draw(void)
{
    stage_handlers_fill();
    for (unsigned int i = 0; i < STAGES; i++) {
        if (stages[i].used) {
            stage_blocks_each(stage_block_queue, &stages[i]);
        }
    }
    Stage *stage = stages;
    for (int i = 0; i < STAGES; i++, stage++) {
        if (stage->used && stage_id_count() > stage->id) {
            stage_message.id = stage->id;
            stage_message.index = i;
            stage_message.call = STAGE_DRAW;
            stage_handlers[stage->id].draw(stage, &stage_message);
        }
    }
    stage_message_end_call(&stage_message);
}

void stage_dispatch_loaded(ModelFile *file, unsigned short id)
{
    if (stage_id_count() <= id) {
        return;
    }
    stage_handlers_fill();
    stage_message.id = id;
    stage_message.call = STAGE_LOADED;
    stage_handlers[id].loaded(file, &stage_message);
    stage_message_end_call(&stage_message);
}

void stage_dispatch_start(Stage *stage, unsigned short id)
{
    if (stage_id_count() <= id) {
        return;
    }
    stage_handlers_fill();
    stage_message.id = id;
    stage_message.call = STAGE_START;
    for (stage_message.index = 0; stage_message.index < STAGES;
         stage_message.index++) {
        if (&stages[stage_message.index] == stage) {
            break;
        }
    }
    stage_handlers[id].start(stage, &stage_message);
    stage_shadow_receivers_take(stage);
    stage_message_end_call(&stage_message);
    stage_blocks_each(stage_block_start, stage);
}

void stage_dispatch_end(Stage *stage, unsigned short id)
{
    if (stage_id_count() <= id) {
        return;
    }
    stage_handlers_fill();
    stage_blocks_each(stage_block_stop, stage);
    stage_message.id = id;
    stage_message.call = STAGE_END;
    for (stage_message.index = 0; stage_message.index < STAGES;
         stage_message.index++) {
        if (&stages[stage_message.index] == stage) {
            break;
        }
    }
    stage_handlers[id].end(stage, &stage_message);
    stage_shadow_receivers_release(stage);
    stage_message_end_call(&stage_message);
}

void stage_dispatch_released(ModelFile *file, unsigned short id)
{
    if (stage_id_count() <= id) {
        return;
    }
    stage_handlers_fill();
    stage_message.id = id;
    stage_message.call = STAGE_END;
    stage_handlers[id].released(file, &stage_message);
    stage_message_end_call(&stage_message);
}

void stage_handlers_fill(void)
{
    if (stage_handlers_filled) {
        return;
    }
    StageHandlers *handlers = stage_handlers;
    for (int i = 0; i < STAGE_IDS; i++, handlers++) {
        if (!handlers->reset) {
            handlers->reset = stage_id_handler_none;
        }
        if (!handlers->enter) {
            handlers->enter = stage_handler_none;
        }
        if (!handlers->leave) {
            handlers->leave = stage_id_handler_none;
        }
        if (!handlers->update) {
            handlers->update = stage_handler_none;
        }
        if (!handlers->step) {
            handlers->step = stage_handler_none;
        }
        if (!handlers->after_step) {
            handlers->after_step = stage_id_handler_none;
        }
        if (!handlers->draw) {
            handlers->draw = stage_handler_none;
        }
        if (!handlers->loaded) {
            handlers->loaded = stage_file_handler_none;
        }
        if (!handlers->start) {
            handlers->start = stage_handler_none;
        }
        if (!handlers->end) {
            handlers->end = stage_handler_none;
        }
        if (!handlers->released) {
            handlers->released = stage_file_handler_none;
        }
    }
    stage_handlers_filled = true;
}

int stage_signal_raise(short id, short key)
{
    int result = 0;
    if (stage_signal_find(id, key)) {
        return 1;
    }
    for (int i = 0; i < STAGE_SIGNALS; i++) {
        // @hack type: this test reads id as unsigned. the short in
        // StageSignal is enough
        if ((unsigned short)stage_message.signals[i].id == stage_id_count()) {
            // @hack spelling: the code reaches each signal by its offset in
            // words, stores id in a first pass and stores the rest in a second.
            // stores to stage_message.signals[i] can replace all of this
            enum { stride = sizeof(StageSignal) / sizeof(unsigned) };
            struct Location {
                int index;
                int words;
            };
            Location here = {i, i * stride};
            Location entry = here;
            int words = entry.words;
            for (int pass = 0; pass < 2; ++pass) {
                StageSignal *signal =
                    (StageSignal *)((char *)&stage_message.signals +
                                    words * sizeof(unsigned));
                if (!pass) {
                    signal->id = id;
                    words = entry.index * stride;
                } else {
                    signal->key = key;
                    signal->steps = 0;
                    signal->raised = scene_clock;
                }
            }
            result = 1;
            break;
        }
    }
    return result;
}

int stage_signal_clear(short id, short key)
{
    int result = 0;
    for (int i = 0; i < STAGE_SIGNALS; i++) {
        if (stage_message.signals[i].id == id &&
            stage_message.signals[i].key == key) {
            stage_message.signals[i].id = stage_id_count();
            result = 1;
            break;
        }
    }
    return result;
}

int stage_signals_clear_unloaded(void)
{
    int count = 0;
    for (int i = 0; i < STAGE_SIGNALS; i++) {
        StageSignal *signal = &stage_message.signals[i];
        // @hack type: id needs no unsigned cast here. StageSignal
        // declares it short
        if (stage_id_count() != (unsigned short)signal->id &&
            !stage_id_is_in_use(signal->id)) {
            signal->id = stage_id_count();
            count++;
        }
    }
    return count;
}

StageSignal *stage_signal_find(short id, short key)
{
    StageSignal *found = NULL;
    for (int i = 0; i < STAGE_SIGNALS; i++) {
        if (stage_message.signals[i].id == id &&
            stage_message.signals[i].key == key) {
            found = &stage_message.signals[i];
            break;
        }
    }
    return found;
}

int stage_id_handler_none(StageMessage *message)
{
    return 0;
}

int stage_handler_none(Stage *stage, StageMessage *message)
{
    return 0;
}

int stage_file_handler_none(ModelFile *file, StageMessage *message)
{
    return 0;
}

int stage_handler_one(Stage *stage, StageMessage *message)
{
    return 1;
}
