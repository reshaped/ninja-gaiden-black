// the voice of the title card that saved_game.card_title picks
#ifndef MENU_STAGE_VOICE_H
#define MENU_STAGE_VOICE_H

#include "sound/play.h"

// return the voice's sound in the voice language, or 0 for a card with none.
// it is a stream sound, with SOUND_STREAM
int title_card_voice_id(void);
void title_card_voice_play(void); // does nothing for a card with none
void title_card_voice_release(void); // stop it, if it plays

// return id without SOUND_STREAM, as sound/stream.h's functions take it
inline int title_card_voice_number(int id)
{
    if (id >= SOUND_STREAM) {
        id -= SOUND_STREAM;
    }
    return id;
}

#endif
