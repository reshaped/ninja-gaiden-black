// the start of EFFECT_SPARK, whose other is the player

#include "character/query.h"
#include "effect/effect.h"
#include "effect/start.h"
#include "math/vector.h"
#include "screen/shade.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_spark_start(Effect *effect, Unit *unit,
                        const unsigned short *variant)
{
    unsigned short value = *variant;
    effect->other = &units[0];
    effect->bound = 1;
    effect->model = unit->model;
    effect->animates = 0;
    effect->life = 180;
    effect->variant = value;
    // @hack redundant: unk_0, which nothing reads
    effect->spark.unk_0 = 150.0F;
    if (effect->variant >= EFFECT_SPARK_LATE_LEVEL) {
        effect->spark.ground_full_scale = 4.0F;
        effect->life = 300;
    } else {
        effect->spark.ground_full_scale = 3.0F;
    }
    effect->spark.ground_scale = 0.0F;
    effect->spark.ground_alpha = 0.0F;
    effect->spark.ring_full_scale = 1.5F;
    effect->spark.ring_scale = 0.0F;
    effect->spark.ring_alpha = 0.0F;
    effect->spark.unk_30 = 1.5F;
    effect->spark.unk_34 = 0.0F;
    effect->spark.unk_38 = 0.0F;
    effect->spark.facing_full_width = 1.5F;
    effect->spark.facing_width = 0.0F;
    effect->spark.facing_full_height = 1.5F;
    effect->spark.facing_height = 0.0F;
    effect->spark.facing_alpha = 0.0F;
    // @hack redundant: start_height set to 1 here, and then to the height
    floats4_set(&effect->spark.piece_scale_x, 1.0F, 1.0F, 1.0F, 1.0F);
    effect->spark.start_height =
        effect->other->points[1].y - effect->other->points[3].y;
    effect->spark_words.struck = 0;
    effect->spark_words.ending = 0;
    effect->spark_words.ending_age = 0;
    effect->spark_words.shown = 1;
    unit_ground_normals_get(0, &effect->spark.rest_normal.x, 0);
    Vector offset;
    vector_scale(&offset, &effect->spark.rest_normal, 0.1F);
    floats3_add(&effect->position.x, effect->other->position, &offset.x);
    {
        EffectLightStart light;
        light.group = 1;
        light.preset = EFFECT_LIGHT_PRESET_SPARK;
        light.priority = 0;
        light.unk_0 = 0;
        light.steps = effect->life - 26;
        Vector at;
        vector_copy3(&at, &effect->other->points[1]);
        at.y += 0.5F;
        effect_start_at(EFFECT_POINT_LIGHT, &at.x, &light, 0, 0);
    }
    effect_sound(EFFECT_SPARK, EFFECT_SPARK_START_SOUND, &units[0].positions[0],
                 unit - units, 0);
    if (effect->variant >= EFFECT_SPARK_LATE_LEVEL) {
        screen_shade_track_add(5, 2, 210, 10);
    } else {
        screen_shade_track_add(5, 2, 140, 10);
    }
}
