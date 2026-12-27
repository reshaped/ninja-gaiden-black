#include "event/template.h"
#include "model/model.h"
#include "unit/create.h"
#include "unit/remove.h"
#include "unit/unit.h"

void unit_rebuild(unsigned char index, Unit *unit)
{
    ModelFile *file;
    ModelFile *model_file;
    ModelFile *second_model_file;
    ModelFile *motion_file;
    SoundBank *sound_bank;
    unit_heap_file_addresses(&template_unit, &file, &model_file,
                             &second_model_file, &motion_file, &sound_bank);
    ModelFile *own_motion_file = unit->motion_file;
    ModelFile *own_model_file = unit->model ? unit->model->file : 0;
    SoundBank *own_sound_bank = unit->sound_bank;
    ModelFile *own_file = unit->file;
    ModelFile *own_second_model_file =
        unit->second_model ? unit->second_model->file : 0;
    // @bug uninitialized: without a file row, unit_heap_file_addresses leaves
    // all five pointers unset. stale stack values can trigger a rebuild
    if (own_motion_file == motion_file && own_model_file == model_file &&
        own_sound_bank == sound_bank && own_file == file &&
        own_second_model_file == second_model_file) {
        unit->stage = template_unit.stage;
        unit->bound_stage = template_unit.stage;
        unit->room = template_unit.room;
        return;
    }
    if (unit->family == UNIT_CHARACTER) {
        unit_remove_character(index, unit);
        unit_create_character(index, &template_unit, &template_info);
        unit_character_items_equip(index);
    } else if (unit->family == UNIT_OBJECT) {
        unit_remove_object(index, unit);
        unit_create_object(&template_unit, &template_object_info);
    } else if (unit->family == UNIT_ITEM) {
        unit_remove_item(index, unit);
        unit_create_item(&template_unit, &template_item_info);
    }
}
