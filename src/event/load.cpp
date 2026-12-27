// load map events. conditions and actions stay in the map file along with the
// state of each action group

#ifdef NGB_ARM64
#include "pack_bindings.h"
#include "file/pack.h"
#endif
#include "event/event.h"
#include "game/play.h"
#include "map/file.h"
#include "save/saved_game.h"

// the word a scan of the event at offset has reached. nothing ends a scan in an
// event that lacks the word it looks for. the xbox reads on past the map file
// into whatever memory follows. arm64 stops there instead
#ifdef NGB_ARM64
#define EVENT_WORD(offset, words)                                              \
    (*ngb::map_event_word((Pack *)map_file, offset, words))
#else
#define EVENT_WORD(offset, words) *words
#endif

void events_load(const unsigned int *offsets)
{
    const unsigned int *entry = offsets;
    events_reset();
    for (int i = 0; *entry; i++, entry++) {
        Event *event = &events[i];
        unsigned int *words = (unsigned int *)(map_file_base() + *entry);
        while (EVENT_WORD(*entry, words) != EVENT_CONDITIONS) {
            switch (*words++) {
            case EVENT_TESTS:
                event->state = EVENT_TESTING;
                // actions is still null, so this does nothing
                event_actions_reset(event);
                break;
            case EVENT_RUNS:
                event->runs = EVENT_WORD(*entry, words++);
                break;
            case EVENT_RUNS_AT_DIFFICULTY: {
                unsigned char difficulty = EVENT_WORD(*entry, words++);
                signed char runs = EVENT_WORD(*entry, words++);
                if (saved_game.difficulty == difficulty) {
                    event->runs = runs;
                }
                break;
            }
            case EVENT_SAVED_TESTING:
                event->saved_testing = 1;
                break;
            case EVENT_STAGE: {
                unsigned short stage = EVENT_WORD(*entry, words++);
                for (unsigned char j = 0; j < EVENT_STAGES; j++) {
                    if (event->stages[j] == EVENT_STAGE_NONE) {
                        event->stages[j] = stage;
                        break;
                    }
                }
                break;
            }
            }
        }
        event->offset = *entry;
        words = (unsigned int *)(map_file_base() + *entry);
        while (EVENT_WORD(*entry, words) != EVENT_CONDITIONS) {
            words++;
        }
        event->conditions = words + 1;
        words = (unsigned int *)(map_file_base() + *entry);
        while (EVENT_WORD(*entry, words) != EVENT_ACTIONS) {
            words++;
        }
        event->actions = words + 1;
    }
}

void event_actions_reset(Event *event)
{
    unsigned int *words = event->actions;
    if (!words) {
        return;
    }
    *words++ = EVENT_GROUP_UNRUN;
    while (*words != EVENT_END) {
        if (*words++ == EVENT_ACTIONS) {
            *words++ = EVENT_GROUP_UNRUN;
        }
    }
}
