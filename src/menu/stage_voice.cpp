// the title cards' voices, by language and title

#include "game/boot.h"
#include "menu/stage_voice.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "sound/play.h"
#include "sound/stream.h"

#define TITLE_CARD_VOICE_TITLES 50

// the voice table reverses the two LANGUAGE_ values
enum TitleVoiceRow {
    TITLE_VOICE_ENGLISH,
    TITLE_VOICE_JAPANESE,
    TITLE_VOICE_ROWS
};

// a stream sound's ID, with SOUND_STREAM, or 0 for a silent title
int title_card_voice_ids[TITLE_VOICE_ROWS][TITLE_CARD_VOICE_TITLES] = {
#include "menu/stage_voice/title_card_voice_ids.inc"
};

int title_card_voice_id(void)
{
    int title = saved_game.card_title;
    int row = TITLE_VOICE_ENGLISH;
    if (title > TITLE_CARD_VOICE_TITLES - 1) {
        title = 0;
    }
    if (system_save.voice_language == LANGUAGE_JAPANESE) {
        row = TITLE_VOICE_JAPANESE;
    }
    return title_card_voice_ids[row][title];
}

void title_card_voice_play(void)
{
    int id = title_card_voice_id();
    if (id == 0 || id == SOUND_NONE) {
        return;
    }
    if (id >= SOUND_STREAM) {
        stream_sound_play(id - SOUND_STREAM, 0);
    } else {
        bank_sound_start(id, SOUND_NO_UNIT);
    }
}

void title_card_voice_release(void)
{
    int id = title_card_voice_id();
    if (id == 0) {
        return;
    }
    if (stream_sound_is_playing(title_card_voice_number(id))) {
        stream_sounds_release(title_card_voice_number(id));
    }
}
