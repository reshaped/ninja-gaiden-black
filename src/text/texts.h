// a text ID packs the group in the high 16 bits and the entry number in the
// low 16 bits
#ifndef TEXT_TEXTS_H
#define TEXT_TEXTS_H

#define TEXT_GROUPS 22
// groups 0 through 10 live in the executable. texts_load reads the rest
#define TEXT_PROGRAM_GROUPS 11
#define TEXT_GROUP_SHIFT 16
#define TEXT_NUMBER_MASK 0xffff
#define TEXT_ID(group, number)                                                 \
    ((group) << TEXT_GROUP_SHIFT | ((number) & TEXT_NUMBER_MASK))

#define ITEM_NAMES_GROUP 0xb // numbered by item
#define CARD_TITLES_GROUP 0x10 // numbered by saved_game.card_title
// chapter titles start at CHAPTER_TITLE_FIRST for chapter 0
#define CHAPTER_TITLE_GROUP 8
#define CHAPTER_TITLE_FIRST 0xe

// language indices for text_for. CHAPTER_TITLE_GROUP and LAUNCH_TEXT_GROUP
// (menu/title_launch.cpp) store the two languages in reverse order. for those
// groups, pass language (game/boot.h) directly to text_for. text_for returns
// null if the language index is at least TEXT_LANGUAGES
#define TEXT_OTHER 0
#define TEXT_JAPANESE 1
#define TEXT_LANGUAGES 2

// the TEXT_ language the screens show. it follows language (game/boot.h), or
// options_language (menu/options.h) on the options pages
extern unsigned char text_language;

struct TextEntry {
    unsigned int id;
    const char *texts[TEXT_LANGUAGES];
};

// group 7. the watched totals (save/watched_totals.h) read their salts, as
// ints, from the memory at and after its first TEXT_OTHER text
extern TextEntry program_texts_7[5];

// call from a task and wait for the first read to finish. a full read
// queue leaves the buffer empty but marked loaded. there is no retry, and
// later file lookups dereference a null count table
void texts_load(void);
// return null for a missing ID or language. call texts_load first for
// groups at or above TEXT_PROGRAM_GROUPS
const char *text_for(unsigned int id, unsigned char language);

// map events separate translations with form feeds in language order
// (game/boot.h). trailing translations may be absent
#define TEXT_SECTION_SLOTS 8
#define TEXT_SECTION_BYTES 0x400
// copy the current language into slot, falling back to the last section.
// the result lasts until the slot is reused. null input returns null.
//
// slot must be below TEXT_SECTION_SLOTS. leave room for a terminator in
// TEXT_SECTION_BYTES. an empty final section makes the copy read past the
// input string
char *text_section_copy(unsigned char slot, const char *text);

#endif
