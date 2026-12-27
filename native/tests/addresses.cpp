#include "actor/actor.h"
#include "actor/commands.h"
#include "actor/operand.h"
#include "model/file.h"
#include "model/model.h"
#include "render/reflector.h"
#include "stage/block.h"
#include "stage/stage.h"
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <initializer_list>

namespace
{
// Synthetic. A script can give these commands a number in place of a word.
// They used to read it from a parameter that no longer existed.
void check_immediate_operands()
{
    Actor actor{};
    for (short value : {7, 90, 31}) {
        const ActorOperand part{ACTOR_OPERAND_INDEX, value};
        const ActorOperand load{ACTOR_OPERAND_INDEX, short(value + 1)};
        const ActorOperand draw{ACTOR_OPERAND_INDEX, short(value + 2)};
        actor_part_select(&actor, &part);
        actor_load_limit_set(&actor, &load);
        actor_draw_limit_set(&actor, &draw);
        assert(actor_operand_part == value && actor.load_limit == value + 1 &&
               actor.draw_limit == value + 2);
    }
    actor_operand_part = 0;
    std::puts("Synthetic actor commands took their numbers from their records");
}
} // namespace

// Synthetic. This caller used to keep the list's live address in the desc.
void check_addresses()
{
    check_immediate_operands();
    // The block's list sits after its desc, and the desc keeps the offset. A
    // kind outside the table takes no shader.
    struct {
        ReflectorDesc desc;
        int textures[2];
    } block{};
    const int offset = int(offsetof(decltype(block), textures));
    block.desc.id = 0x7ead;
    block.desc.kind = -1;
    block.desc.texture_count = 2;
    block.desc.textures = offset;
    Model model{};
    Stage stage{};
    stage.model = &model;
    reflector_block_start(&stage, &block.desc);
    auto *reflector = reflector_find(nullptr, block.desc.id);
    assert(reflector && reflector->textures == block.textures);
    assert(block.desc.textures == offset);
    // The id is taken now, so starting the block again makes no reflector.
    reflector_block_start(&stage, &block.desc);
    assert(reflector->textures == block.textures);
    *reflector = {};
    assert(!reflector_find(nullptr, block.desc.id));
    // An offset of 0 means the block has no list.
    block.desc.textures = 0;
    reflector_block_start(&stage, &block.desc);
    reflector = reflector_find(nullptr, block.desc.id);
    assert(reflector && !reflector->textures);
    *reflector = {};
    std::puts("Synthetic reflectors kept a list's whole address, took a second "
              "start and went without a list");
}
