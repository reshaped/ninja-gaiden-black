// pad diagram in the code menu, and the row of buttons entered so far

#include <xbox.h>
#include <xinput.h>
#include "game/boot.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "math/vector.h"
#include "menu/code_menu.h"
#include "menu/transition.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "system/main.h"
#include "ui/draw_list.h"
#include "ui/sprite.h"

void pad_diagram_alt_draw(void);
void pad_diagram_draw(void);

#define PAD_LEFT_TRIGGER_IMAGE 0x36f
#define PAD_RIGHT_TRIGGER_IMAGE 0x370
#define PAD_Y_IMAGE 0x371
#define PAD_B_IMAGE 0x372
#define PAD_A_IMAGE 0x373
#define PAD_X_IMAGE 0x374
#define PAD_EXTRA_IMAGE 0x376
#define PAD_IMAGE 0x377
#define PAD_ALT_IMAGE 0x36d
#define PAD_ALT_JAPAN_OVERLAY_IMAGE 0x36e

#define ENTRY_SIDE_IMAGE 0x36a
#define ENTRY_HEADING_IMAGE 0x36b
#define ENTRY_HEADING_JAPANESE_IMAGE 0x36c
#define NEXT_BUTTON_IMAGE 0x375

// the first button's centre and the distance between centres, in pixels
#define ENTERED_X 254
#define ENTERED_SPACING 42
#define ENTERED_Y 398

void code_menu_entry_draw(const PageRequest *request)
{
    // by a letter's index in code_letters. -1 means no button enters it
    int button_images[] = {PAD_A_IMAGE,
                           PAD_B_IMAGE,
                           PAD_X_IMAGE,
                           PAD_Y_IMAGE,
                           -1,
                           -1,
                           PAD_LEFT_TRIGGER_IMAGE,
                           PAD_RIGHT_TRIGGER_IMAGE,
                           -1,
                           -1,
                           -1};
    int middle = present_parameters.BackBufferWidth / 2;
    // @hack type: backdrop stores a colour as a Vector. a FloatColor
    // can hold it
    Vector backdrop = {24.0F, 0.0F, 122.0F, 255.0F};
    // with blending off, quad_queue_panel ignores the three black corners
    Panel panel;
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = 0;
    panel.y = 0;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = present_parameters.BackBufferHeight;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_pack(&backdrop.x);
    panel.order = CODE_PANEL_ORDER;
    panel_queue(&panel);
    Sprite sprite;
    sprite_init(&sprite, CODE_FRAME_IMAGE, middle, ENTERED_Y,
                CODE_IMAGE_ORDER - 1);
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, CODE_FRAME_IMAGE, middle, ENTERED_Y,
                CODE_IMAGE_ORDER - 1);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite_init(&sprite, ENTRY_SIDE_IMAGE, 124, 336, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    switch (player_pad_kind()) {
    case XINPUT_DEVSUBTYPE_GC_GAMEPAD_ALT:
        pad_diagram_alt_draw();
        break;
    default:
        pad_diagram_draw();
        break;
    }
    if (language != LANGUAGE_JAPANESE) {
        sprite_init(&sprite, ENTRY_HEADING_IMAGE, 360, 51, CODE_IMAGE_ORDER);
    } else {
        sprite_init(&sprite, ENTRY_HEADING_JAPANESE_IMAGE, 360, 51,
                    CODE_IMAGE_ORDER);
    }
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, CODE_PROMPT_IMAGE, 158, 303, CODE_IMAGE_ORDER);
    sprite.scale_x = sprite.scale_y = 0.8F;
    sprite_queue(&sprite);
    // letters without images take no space in the row
    //
    // @hack spelling: the loop runs through i == request->index to draw the
    // next place. that draw can follow the loop
    int x = ENTERED_X;
    for (unsigned int i = 0; i <= request->index; i++) {
        if (request->index != i) {
            int image = button_images[request->ids[i]];
            if (image < 0) {
                continue;
            }
            sprite_init(&sprite, image, x, ENTERED_Y, CODE_IMAGE_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite_queue(&sprite);
            x += ENTERED_SPACING;
        } else if (request->index < CODE_BUTTONS) {
            sprite_init(&sprite, NEXT_BUTTON_IMAGE, x, ENTERED_Y,
                        CODE_IMAGE_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite_queue(&sprite);
            // @hack redundant: x advanced past the last place
            x += ENTERED_SPACING;
        }
    }
}

#define DIAGRAM_TOP_ORDER (CODE_IMAGE_ORDER + 1)
// starts, bends and ends follow the order of the seven button images
#define DIAGRAM_LEFT_TRIGGER 0
#define DIAGRAM_RIGHT_TRIGGER 1
#define DIAGRAM_Y 2
#define DIAGRAM_B 3
#define DIAGRAM_A 4
#define DIAGRAM_X 5
#define DIAGRAM_EXTRA 6
#define DIAGRAM_LINES 7
#define PICTURE_SCALE 1.2F

static inline void diagram_line_queue(ScreenLine *line, const short *from,
                                      const short *to)
{
    line->x0 = from[0];
    line->y0 = from[1];
    line->x1 = to[0];
    line->y1 = to[1];
    quad_queue_line(&quad_queue, line);
}

// widescreen narrows the pad image. move the endpoints and bends to match
void pad_diagram_alt_draw(void)
{
    short starts[DIAGRAM_LINES][2] = {{197, 90},  {505, 99},  {566, 149},
                                      {580, 231}, {555, 298}, {471, 330},
                                      {134, 214}};
    short ends[DIAGRAM_LINES][2] = {{276, 122}, {439, 122}, {442, 149},
                                    {465, 167}, {442, 185}, {419, 168},
                                    {243, 192}};
    short wide_ends[DIAGRAM_LINES][2] = {{291, 122}, {424, 122}, {427, 149},
                                         {444, 167}, {427, 185}, {407, 168},
                                         {266, 192}};
    short bends[DIAGRAM_LINES][2] = {{244, 90},  {462, 99}, {0, 0},
                                     {529, 231}, {0, 0},    {419, 276},
                                     {158, 192}};
    short wide_bends[DIAGRAM_LINES][2] = {{259, 90},  {447, 99}, {0, 0},
                                          {508, 231}, {0, 0},    {407, 276},
                                          {158, 192}};
    short (*start)[2];
    short (*bend)[2];
    short (*end)[2];
    float narrow;
    if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        narrow = 0.8F;
        start = starts;
        end = wide_ends;
        bend = wide_bends;
    } else {
        narrow = 1.0F;
        start = starts;
        end = ends;
        bend = bends;
    }
    int screen_width = present_parameters.BackBufferWidth;
    Sprite sprite;
    sprite_init(&sprite, PAD_LEFT_TRIGGER_IMAGE, 160, 75, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_RIGHT_TRIGGER_IMAGE, 510, 85, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_Y_IMAGE, 572, 137, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_B_IMAGE, 584, 217, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_A_IMAGE, 553, 282, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_X_IMAGE, 477, 315, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_EXTRA_IMAGE, 93, 217, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_ALT_IMAGE, screen_width / 2, 203,
                CODE_IMAGE_ORDER);
    float scale_x = narrow * PICTURE_SCALE;
    sprite.scale_x = scale_x;
    sprite.scale_y = PICTURE_SCALE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    if (XGetGameRegion() == XC_GAME_REGION_JAPAN) {
        sprite_init(&sprite, PAD_ALT_JAPAN_OVERLAY_IMAGE, 355, 164,
                    DIAGRAM_TOP_ORDER);
        sprite.scale_x = scale_x;
        sprite.scale_y = PICTURE_SCALE;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite_queue(&sprite);
    }
    unsigned int i = 0;
    ScreenLine line;
    // @hack type: white is a Vector that feeds color_pack. a FloatColor can
    // carry the same four values
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    line.color = line.color_end = color_pack(&white.x);
    line.blend = QUAD_BLEND_ALPHA;
    line.blended = 0;
    line.width = 2;
    line.order = DIAGRAM_TOP_ORDER;
    for (; i < DIAGRAM_LINES; i++, start++, end++, bend++) {
        switch (i) {
        case DIAGRAM_LEFT_TRIGGER:
        case DIAGRAM_RIGHT_TRIGGER:
        case DIAGRAM_B:
        case DIAGRAM_X:
        case DIAGRAM_EXTRA:
            diagram_line_queue(&line, *start, *bend);
            diagram_line_queue(&line, *bend, *end);
            break;
        default:
            diagram_line_queue(&line, *start, *end);
            break;
        }
    }
}

// the default diagram also appears with no pad connected. the B and extra
// lines run straight here even though the tables include bends for them
void pad_diagram_draw(void)
{
    short starts[DIAGRAM_LINES][2] = {{197, 90},  {505, 99},  {566, 155},
                                      {580, 211}, {580, 258}, {555, 310},
                                      {340, 245}};
    short ends[DIAGRAM_LINES][2] = {{276, 108}, {439, 108}, {432, 155},
                                    {465, 167}, {462, 190}, {434, 178},
                                    {190, 267}};
    short wide_ends[DIAGRAM_LINES][2] = {{291, 108}, {424, 108}, {417, 155},
                                         {438, 167}, {438, 189}, {420, 178},
                                         {190, 267}};
    short bends[DIAGRAM_LINES][2] = {{244, 90},  {462, 99}, {0, 0},
                                     {529, 211}, {0, 0},    {434, 190},
                                     {340, 260}};
    short wide_bends[DIAGRAM_LINES][2] = {{259, 90},  {447, 99}, {0, 0},
                                          {508, 231}, {0, 0},    {420, 190},
                                          {340, 260}};
    short (*start)[2];
    short (*bend)[2];
    short (*end)[2];
    float narrow;
    if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        narrow = 0.8F;
        start = starts;
        end = wide_ends;
        bend = wide_bends;
    } else {
        narrow = 1.0F;
        start = starts;
        end = ends;
        bend = bends;
    }
    int screen_width = present_parameters.BackBufferWidth;
    Sprite sprite;
    sprite_init(&sprite, PAD_LEFT_TRIGGER_IMAGE, 160, 75, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_RIGHT_TRIGGER_IMAGE, 510, 85, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_Y_IMAGE, 572, 137, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_B_IMAGE, 584, 197, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_A_IMAGE, 584, 252, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_X_IMAGE, 563, 300, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_EXTRA_IMAGE, 120, 260, CODE_IMAGE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, PAD_IMAGE, screen_width / 2, 203, CODE_IMAGE_ORDER);
    float scale_x = narrow * PICTURE_SCALE;
    sprite.scale_x = scale_x;
    sprite.scale_y = PICTURE_SCALE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    unsigned int i = 0;
    ScreenLine line;
    // @hack type: white is held in a Vector. a FloatColor can hold it
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    line.color = line.color_end = color_pack(&white.x);
    line.blend = QUAD_BLEND_ALPHA;
    line.blended = 0;
    line.width = 2;
    line.order = DIAGRAM_TOP_ORDER;
    for (; i < DIAGRAM_LINES; i++, start++, end++, bend++) {
        switch (i) {
        case DIAGRAM_LEFT_TRIGGER:
        case DIAGRAM_RIGHT_TRIGGER:
        case DIAGRAM_X:
            diagram_line_queue(&line, *start, *bend);
            diagram_line_queue(&line, *bend, *end);
            break;
        default:
            diagram_line_queue(&line, *start, *end);
            break;
        }
    }
}
