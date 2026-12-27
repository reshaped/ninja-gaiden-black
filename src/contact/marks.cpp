// move-specific marks take priority over subclass and class defaults

#include "contact/mark.h"
#include "math/vector.h"
#include "model/file.h"
#include "unit/unit.h"

// count marks by scanning for type words
//
// @hack link: forcing this inline preserves the code in unit_contact_marks
static __forceinline unsigned char marks_count(const int *run, int words)
{
    unsigned char count = 0;
    for (int i = 0; i < words; i++, run++) {
        if (*run == MARK_SPHERE || *run == MARK_CAPSULE ||
            *run == MARK_SEGMENT || *run == MARK_BOX) {
            count++;
        }
    }
    return count;
}

int *unit_contact_ops(Unit *unit, unsigned char list)
{
    int *ops = 0;
    ModelFile *file = unit->file;
    if (file) {
        ContactSection *section =
            (ContactSection *)pack_entry(&file->pack, UNIT_OWN_FILE_CONTACTS);
        if (!section) {
            return 0;
        }
#ifdef NGB_ARM64
        if (!section->lists_offset) {
            return 0;
        }
        int *offsets = (int *)((char *)section + section->lists_offset);
#else
        int *offsets = section->lists;
        if (!offsets) {
            return 0;
        }
        offsets = (int *)((char *)offsets + (int)section);
#endif
        if (!offsets[list]) {
            return 0;
        }
        ops = (int *)((char *)section + offsets[list]);
    }
    return ops;
}

// a _NO_RUN op suppresses the marks. _CARRIED and CARRIER_ both require a
// matching carrier family and kind. _CARRIED checks the unit's own move,
// subclass or class. CARRIER_ checks the carrier's
#define CONTACT_OP_MOVE 0x90000001
#define CONTACT_OP_MOVE_NO_RUN 0x90000002
#define CONTACT_OP_MOVE_CARRIED 0x90000003
#define CONTACT_OP_CARRIER_MOVE 0x90000004
#define CONTACT_OP_SUBCLASS 0x90000005
#define CONTACT_OP_SUBCLASS_NO_RUN 0x90000006
#define CONTACT_OP_SUBCLASS_CARRIED 0x90000007
#define CONTACT_OP_CARRIER_SUBCLASS 0x90000008
#define CONTACT_OP_CLASS 0x90000009
#define CONTACT_OP_CLASS_NO_RUN 0x9000000a
#define CONTACT_OP_CLASS_CARRIED 0x9000000b
#define CONTACT_OP_CARRIER_CLASS 0x9000000c

// try move, subclass and class in order. the last match at the first successful
// level wins
int *unit_contact_marks(Unit *unit, int *ops, unsigned char *count)
{
    bool found = false;
    int *run = 0;
    ModelFile *file = unit->file;
    char *section = (char *)pack_entry(&file->pack, UNIT_OWN_FILE_CONTACTS);
    for (int *op = ops; *op != CONTACT_OP_END;) {
        switch (*op++) {
        case CONTACT_OP_MOVE: {
            int words = *op++;
            int key = *op++;
            int offset = *op++;
            if (key == unit->move) {
                run = (int *)(section + offset);
                *count = marks_count(run, words);
                found = true;
            }
            break;
        }
        case CONTACT_OP_MOVE_NO_RUN: {
            int key = *op++;
            if (key == unit->move) {
                run = 0;
                *count = 0;
                found = true;
            }
            break;
        }
        case CONTACT_OP_MOVE_CARRIED: {
            int words = *op++;
            int key = *op++;
            int offset = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == unit->move && family == carrier->family &&
                    kind == carrier->kind) {
                    run = (int *)(section + offset);
                    *count = marks_count(run, words);
                    found = true;
                }
            }
            break;
        }
        case CONTACT_OP_CARRIER_MOVE: {
            int words = *op++;
            int key = *op++;
            int offset = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == carrier->move && family == carrier->family &&
                    kind == carrier->kind) {
                    run = (int *)(section + offset);
                    *count = marks_count(run, words);
                    found = true;
                }
            }
            break;
        }
        }
    }
    if (found) {
        return run;
    }
    for (int *op = ops; *op != CONTACT_OP_END;) {
        switch (*op++) {
        case CONTACT_OP_SUBCLASS: {
            int words = *op++;
            int key = *op++;
            int offset = *op++;
            if (key == unit->move_subclass) {
                run = (int *)(section + offset);
                *count = marks_count(run, words);
                found = true;
            }
            break;
        }
        case CONTACT_OP_SUBCLASS_NO_RUN: {
            int key = *op++;
            if (key == unit->move_subclass) {
                run = 0;
                *count = 0;
                found = true;
            }
            break;
        }
        case CONTACT_OP_SUBCLASS_CARRIED: {
            int words = *op++;
            int key = *op++;
            int offset = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == unit->move_subclass && family == carrier->family &&
                    kind == carrier->kind) {
                    run = (int *)(section + offset);
                    *count = marks_count(run, words);
                    found = true;
                }
            }
            break;
        }
        case CONTACT_OP_CARRIER_SUBCLASS: {
            int words = *op++;
            int key = *op++;
            int offset = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == carrier->move_subclass &&
                    family == carrier->family && kind == carrier->kind) {
                    run = (int *)(section + offset);
                    *count = marks_count(run, words);
                    found = true;
                }
            }
            break;
        }
        }
    }
    if (found) {
        return run;
    }
    for (int *op = ops; *op != CONTACT_OP_END;) {
        switch (*op++) {
        case CONTACT_OP_CLASS: {
            int words = *op++;
            int key = *op++;
            int offset = *op++;
            if (key == unit->move_class) {
                run = (int *)(section + offset);
                *count = marks_count(run, words);
            }
            break;
        }
        case CONTACT_OP_CLASS_NO_RUN: {
            int key = *op++;
            if (key == unit->move_class) {
                run = 0;
                *count = 0;
            }
            break;
        }
        case CONTACT_OP_CLASS_CARRIED: {
            int words = *op++;
            int key = *op++;
            int offset = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == unit->move_class && family == carrier->family &&
                    kind == carrier->kind) {
                    run = (int *)(section + offset);
                    *count = marks_count(run, words);
                }
            }
            break;
        }
        case CONTACT_OP_CARRIER_CLASS: {
            int words = *op++;
            int key = *op++;
            int offset = *op++;
            int family = *op++;
            int kind = *op++;
            if (unit->carrier != UNIT_NONE) {
                Unit *carrier = &units[unit->carrier];
                if (key == carrier->move_class && family == carrier->family &&
                    kind == carrier->kind) {
                    run = (int *)(section + offset);
                    *count = marks_count(run, words);
                }
            }
            break;
        }
        }
    }
    return run;
}

int *mark_sphere_read(int *p, MarkSphere *out)
{
    p++;
    out->part = (unsigned char)*p;
    p++;
    out->centre[0] = *(float *)p;
    p++;
    out->centre[1] = *(float *)p;
    p++;
    out->centre[2] = *(float *)p;
    p++;
    out->radius_from = *(float *)p;
    p++;
    out->radius_to = *(float *)p;
    p++;
    out->ramp_steps = (unsigned short)*p;
    out->used = 1;
    p++;
    return p;
}

int *mark_capsule_read(int *p, MarkCapsule *out)
{
    p++;
    out->part = (unsigned char)*p;
    p++;
    out->start[0] = *(float *)p;
    p++;
    out->start[1] = *(float *)p;
    p++;
    out->start[2] = *(float *)p;
    p++;
    out->end[0] = *(float *)p;
    p++;
    out->end[1] = *(float *)p;
    p++;
    out->end[2] = *(float *)p;
    p++;
    out->radius_from = *(float *)p;
    p++;
    out->radius_to = *(float *)p;
    p++;
    out->ramp_steps = (unsigned short)*p;
    out->used = 1;
    p++;
    return p;
}

int *mark_segment_read(int *p, MarkSegment *out)
{
    p++;
    out->part = (unsigned char)*p;
    p++;
    out->is_travel = (unsigned char)*p;
    p++;
    out->start.x = *(float *)p;
    p++;
    out->start.y = *(float *)p;
    p++;
    out->start.z = *(float *)p;
    p++;
    out->start.w = 1.0F;
    out->end.x = *(float *)p;
    p++;
    out->end.y = *(float *)p;
    p++;
    out->end.z = *(float *)p;
    out->end.w = 1.0F;
    out->used = 1;
    p++;
    return p;
}

int *mark_box_read(int *p, MarkBox *out)
{
    p++;
    out->part = (unsigned char)*p;
    p++;
    out->corner[0] = *(float *)p;
    p++;
    out->corner[1] = *(float *)p;
    p++;
    out->corner[2] = *(float *)p;
    p++;
    out->size[0] = *(float *)p;
    p++;
    out->size[1] = *(float *)p;
    p++;
    out->size[2] = *(float *)p;
    p++;
    out->angles[0] = *(float *)p;
    p++;
    out->angles[1] = *(float *)p;
    p++;
    out->angles[2] = *(float *)p;
    out->used = 1;
    p++;
    return p;
}
