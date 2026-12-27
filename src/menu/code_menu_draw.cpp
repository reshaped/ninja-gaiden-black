// the code menu's pages, but for the one that enters a code

#include "game/boot.h"
#include "math/vector.h"
#include "menu/code_menu.h"
#include "menu/transition.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "system/main.h"
#include "ui/draw_list.h"
#include "ui/sprite.h"

void code_menu_title_draw(void);
void code_menu_choices_draw(const PageRequest *request);

int code_menu_draw(const PageRequest *request)
{
    code_menu_drawn = 1;
    switch (request->choice) {
    case CODE_CHOICE_TITLE:
        code_menu_title_draw();
        break;
    case CODE_CHOICE_PICKING:
    case CODE_CHOICE_ASKING:
        code_menu_choices_draw(request);
        break;
    case CODE_CHOICE_ENTERING:
        code_menu_entry_draw(request);
        break;
    }
    return 0;
}

#define TITLE_TOP_IMAGE 0x351
#define TITLE_BOTTOM_IMAGE 0x352

void code_menu_title_draw(void)
{
    // @hack type: black and blue are Vectors rather than FloatColors
    Vector black = {0.0F, 0.0F, 0.0F, 255.0F};
    Vector blue = {0.0F, 0.0F, 255.0F, 255.0F};
    int middle = present_parameters.BackBufferWidth / 2;
    Panel panel;
    panel.x = 0;
    panel.y = 0;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = present_parameters.BackBufferHeight;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = color_pack(&black.x);
    panel.color_top_right = color_pack(&black.x);
    panel.color_bottom_left = color_pack(&blue.x);
    panel.color_bottom_right = color_pack(&blue.x);
    panel.blended = 1;
    panel.order = CODE_PANEL_ORDER;
    panel_queue(&panel);
    Sprite sprite;
    sprite_init(&sprite, TITLE_TOP_IMAGE, middle, 170, CODE_IMAGE_ORDER);
    sprite.scale_y = 1.1F;
    sprite.scale_x = 1.1F;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_BOTTOM_IMAGE, middle, 413, CODE_IMAGE_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, CODE_PROMPT_IMAGE, middle, 326, CODE_IMAGE_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
}

#define CODE_DIMMED 0.5F
#define GAME_HEADING_IMAGE 0x37a
#define GAME_HEADING_JAPANESE_IMAGE 0x37b
#define ANSWER_PLAY_IMAGE 0x353
#define ANSWER_ENTER_IMAGE 0x354

// the first game's images. the others' follow in turn
#define FIRST_OFFERED_IMAGE 0x355
#define FIRST_OFFERED_JAPANESE_IMAGE 0x358
#define FIRST_UNAVAILABLE_IMAGE 0x35b
#define FIRST_UNAVAILABLE_JAPANESE_IMAGE 0x35e
#define FIRST_NAME_IMAGE 0x361
#define FIRST_NAME_JAPANESE_IMAGE 0x364

#define GAMES_X 165
#define GAMES_Y 179
#define GAMES_SPACING 195
#define GAMES_SCALE 1.2F
#define GAMES_WIDE_SCALE 0.8F // across, on a widescreen display
#define NAME_Y 324
#define NAME_SCALE 1.3F

void code_menu_choices_draw(const PageRequest *request)
{
    // @hack type: store the colors in Vector rather than FloatColor
    Vector dark_blue = {16.0F, 0.0F, 80.0F, 255.0F};
    Vector black = {0.0F, 0.0F, 0.0F, 255.0F};
    float scale_x = 1.0F;
    int middle = present_parameters.BackBufferWidth / 2;
    if (request->choice == CODE_CHOICE_PICKING) {
        code_menu_choice = request->index;
    }
    if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        scale_x = GAMES_WIDE_SCALE;
    }
    int name_image = FIRST_NAME_IMAGE;
    int offered_image = FIRST_OFFERED_IMAGE;
    int not_offered_image = FIRST_UNAVAILABLE_IMAGE;
    if (language == LANGUAGE_JAPANESE) {
        name_image = FIRST_NAME_JAPANESE_IMAGE;
        offered_image = FIRST_OFFERED_JAPANESE_IMAGE;
        not_offered_image = FIRST_UNAVAILABLE_JAPANESE_IMAGE;
    }
    // @hack redundant: the black corners stored even though blending is off
    Panel panel;
    unsigned int corner = color_pack(&black.x);
    panel.color_bottom_right = corner;
    panel.color_bottom_left = corner;
    panel.color_top_right = corner;
    panel.x = 0;
    panel.y = 0;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = present_parameters.BackBufferHeight;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_pack(&dark_blue.x);
    panel.order = CODE_PANEL_ORDER;
    panel_queue(&panel);
    Sprite sprite;
    int x = GAMES_X;
    for (int i = 0; i < CODE_MENU_GAMES; i++) {
        // @hack redundant: the offered image replaced after sprite_init for
        // an unavailable game
        sprite_init(&sprite, offered_image + i, x, GAMES_Y, CODE_IMAGE_ORDER);
        if (request->kinds[i] != CODE_GAME_OFFERED) {
            sprite.image = not_offered_image + i;
        }
        sprite.scale_x = scale_x * GAMES_SCALE;
        sprite.scale_y = GAMES_SCALE;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        // @hack spelling: request->index used while picking, where
        // code_menu_choice already holds it
        if (request->choice == CODE_CHOICE_PICKING) {
            if (request->index != i) {
                sprite.shade = CODE_DIMMED;
            }
        } else if (code_menu_choice != i) {
            sprite.shade = CODE_DIMMED;
        }
        sprite_queue(&sprite);
        x += GAMES_SPACING;
    }
    sprite_init(&sprite, CODE_FRAME_IMAGE, middle, NAME_Y,
                CODE_IMAGE_ORDER - 1);
    sprite.scale_y = NAME_SCALE;
    sprite.scale_x = NAME_SCALE;
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, CODE_FRAME_IMAGE, middle, NAME_Y,
                CODE_IMAGE_ORDER - 1);
    sprite.scale_y = NAME_SCALE;
    sprite.scale_x = NAME_SCALE;
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    int image;
    if (request->choice == CODE_CHOICE_PICKING) {
        image = name_image + request->index;
    } else {
        image = name_image + code_menu_choice;
    }
    sprite_init(&sprite, image, middle, NAME_Y, CODE_IMAGE_ORDER);
    sprite.scale_y = NAME_SCALE;
    sprite.scale_x = NAME_SCALE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    if (language != LANGUAGE_JAPANESE) {
        sprite_init(&sprite, GAME_HEADING_IMAGE, middle, 75, CODE_IMAGE_ORDER);
    } else {
        sprite_init(&sprite, GAME_HEADING_JAPANESE_IMAGE, middle, 75,
                    CODE_IMAGE_ORDER);
    }
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    if (request->choice != CODE_CHOICE_PICKING) {
        // @hack redundant: both answers repeat sprite_init's anchor
        sprite_init(&sprite, ANSWER_PLAY_IMAGE, 141, 391, CODE_IMAGE_ORDER);
        if (request->index != CODE_ANSWER_PLAY) {
            sprite.shade = CODE_DIMMED;
        }
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        sprite_queue(&sprite);
        sprite_init(&sprite, ANSWER_ENTER_IMAGE, 323, 391, CODE_IMAGE_ORDER);
        if (request->index != CODE_ANSWER_ENTER) {
            sprite.shade = CODE_DIMMED;
        }
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        sprite_queue(&sprite);
    } else {
        sprite_init(&sprite, CODE_PROMPT_IMAGE, middle, 398, CODE_IMAGE_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite_queue(&sprite);
    }
}
