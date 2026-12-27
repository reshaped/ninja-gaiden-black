// grid for the movie viewer. on a page change, entries leave on one side and
// the next page enters from the other

#include <stdio.h>
#include <xbox.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "file/load.h"
#include "game/boot.h"
#include "game/frame.h"
#include "input/pad.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/banner.h"
#include "menu/movie_viewer.h"
#include "menu/style.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "system/main.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "menu/viewer_grid/values.inc"

int viewer_grid_entry_slide(Transition *transition, const PageRequest *request,
                            int index, Sprite *sprite);

#define GRID_COLUMNS 4
#define GRID_X 160 // the middle of the first column, in pixels
#define GRID_COLUMN_SPACING 136 // in pixels

short unread_438998 = VIEWER_UNREAD_INITIAL;

Vector menu_base_color = {
#include "menu/viewer_grid/menu_base_color.inc"
};

#define SLIDE_LEFT 1
#define SLIDE_RIGHT 2
short viewer_grid_slide; // SLIDE_LEFT, SLIDE_RIGHT or 0 at rest

unsigned short viewer_grid_page;

short viewer_grid_scroll; // nothing reads it

// the steps drawn since the reset, by which the cursor and number box pulse
unsigned int viewer_grid_steps;

int viewer_grid_font; // nothing reads it

unsigned short viewer_grid_cursor;

void viewer_grid_reset(void)
{
    viewer_grid_steps = 0;
    viewer_grid_scroll = 0;
    viewer_grid_page = 0;
    viewer_grid_cursor = 0;
    viewer_grid_slide = 0;
    unread_438998 = 1;
    transition_stop(&viewer_grid_transition);
    // @hack spelling: set FONT_OTHER before the test rather than using a
    // conditional expression
    viewer_grid_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        viewer_grid_font = FONT_FULL_WIDTH;
    }
    item_slots_release();
}

// where the sides' images stand, in pixels
#define SIDE_LEFT_X 56
#define SIDE_RIGHT_X 639
#define SIDE_Y 226
#define LEFT_SIDE_IMAGE 0x347
#define RIGHT_SIDE_IMAGE 0x348
#define SIDE_ORDER 0x1e1

int viewer_grid_sides_step_draw(Transition *transition)
{
    viewer_grid_scroll = -(float_to_int(++viewer_grid_steps * 0.5F) %
                           (present_parameters.BackBufferHeight * 2 - 8));
    Sprite sprite;
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    sprite_init(&sprite, LEFT_SIDE_IMAGE, SIDE_LEFT_X, SIDE_Y, SIDE_ORDER);
    sprite.alpha = transition->fade_other;
    sprite_queue(&sprite);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::right);
#endif
    sprite_init(&sprite, RIGHT_SIDE_IMAGE, SIDE_RIGHT_X, SIDE_Y, SIDE_ORDER);
    sprite.alpha = transition->fade_other;
    sprite_queue(&sprite);
    return 0;
}

// how far the page's number and the prompt drop at a fade of 1, in pixels
#define TEXT_DROP 150.0F
#define PAGE_NUMBER_TEXT_ID 0x66
#define NUMBER_X 104
#define NUMBER_Y 425
#define NUMBER_BOX_IMAGE 0xba
#define NUMBER_BOX_WIDTH 85 // the image's, in pixels
#define NUMBER_BOX_HEIGHT 25
#define NUMBER_BOX_ORDER 0x1cc // number draws one order higher
// draw the selected entry one order above the others and the cursor two orders
// above them
#define ENTRY_ORDER 0x1c2
#define VIEWER_CURSOR_IMAGE 0x346
#define CURSOR_X 195 // in the first column, in pixels
#define CURSOR_RISE 4 // above the middle of its row, in pixels

int viewer_grid_page_draw(Transition *transition, const PageRequest *request)
{
    short rows[3] = {145, 248, 351}; // the middle of each row, in pixels
    float narrow;
    int nearer;
    if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        narrow = 0.8F;
        nearer = -6;
    } else {
        narrow = 1.0F;
        nearer = 0;
    }
    short drop = (short)(transition->fade * TEXT_DROP);
    float slow = pulse_between(viewer_grid_steps, steps_per_second, 179, 255);
    float fast =
        pulse_between(viewer_grid_steps, steps_per_second >> 1, 128, 255);
    Vector color;
    vector_copy(&color, &menu_base_color);
    color.w = slow * 255.0F;
    Vector box;
    const char *format = text_for(PAGE_NUMBER_TEXT_ID, text_language);
    if (format) {
        char number[0x100];
        sprintf(number, format, viewer_grid_page + 1);
        Label label;
        label_init(&label, number, NUMBER_X, drop + NUMBER_Y,
                   NUMBER_BOX_ORDER + 1, FONT_OTHER);
        label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        label.scale_x = label.scale_y = 0.8F;
        label.alpha = transition->fade_other;
        label_measure(&box, &label);
        label_draw(&label);
    }
    // box is unset where no format is found. both text languages have one
    Sprite sprite;
    sprite_init(&sprite, NUMBER_BOX_IMAGE, NUMBER_X, drop + NUMBER_Y,
                NUMBER_BOX_ORDER);
    sprite.scale_x = box.z * (1.0F / NUMBER_BOX_WIDTH);
    sprite.scale_y = box.w * (1.0F / NUMBER_BOX_HEIGHT);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.color = color_pack(&color.x);
    sprite.alpha = transition->fade_other * slow;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
    int first_image =
        image_catalog_image(viewer_grid_page, CATALOG_VIEWER_PAGE, 0);
    // movie_menu_links keeps the cursor within the page's entries
    int chosen_slide;
    for (int i = 0; i < VIEWER_PAGE_ENTRIES; i++) {
        if (i + viewer_grid_page * VIEWER_PAGE_ENTRIES >= VIEWER_ENTRIES) {
            continue;
        }
        sprite_init(&sprite, first_image + i,
                    (i % GRID_COLUMNS) * GRID_COLUMN_SPACING + GRID_X,
                    rows[i / GRID_COLUMNS], ENTRY_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        if (viewer_grid_cursor != i) {
            sprite.scale_x = sprite.scale_y = 0.86F;
            sprite.shade = 0.6F;
        } else {
            sprite.order = ENTRY_ORDER + 1;
        }
        sprite.scale_x *= narrow;
        int slide = viewer_grid_entry_slide(transition, request, i, &sprite);
        if (viewer_grid_cursor == i) {
            chosen_slide = slide;
        }
        sprite_queue(&sprite);
    }
    sprite_init(&sprite, VIEWER_CURSOR_IMAGE,
                (viewer_grid_cursor % GRID_COLUMNS) * GRID_COLUMN_SPACING +
                    chosen_slide + CURSOR_X,
                rows[viewer_grid_cursor / GRID_COLUMNS] - CURSOR_RISE,
                ENTRY_ORDER + 2);
    sprite.alpha = transition->fade_other * fast;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.x += nearer;
    sprite.scale_x = narrow;
    sprite_queue(&sprite);
    return 0;
}

#define PROMPT_X 648
#define PROMPT_Y 435
#define PROMPT_ORDER 0x1cc

int viewer_grid_prompt_draw(void)
{
    // @hack type: force 16-byte alignment on a short
    __declspec(align(16)) short drop =
        (short)(viewer_grid_transition.fade * TEXT_DROP);
    // @hack spelling: the test casts language to unsigned char and checks only
    // the low byte. language != LANGUAGE_JAPANESE compares the whole value
    unsigned char text_in;
    if ((unsigned char)language != LANGUAGE_JAPANESE) {
        text_in = TEXT_OTHER;
    } else {
        text_in = TEXT_JAPANESE;
    }
    const char *text = text_for(PICK_PROMPT_TEXT_ID, text_in);
    if (text) {
        Label label;
        label_init(&label, text, PROMPT_X, drop + PROMPT_Y, PROMPT_ORDER,
                   FONT_OTHER);
        label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
        label.scale_x = label.scale_y = 0.9F;
        label.alpha = viewer_grid_transition.fade_other * 0.9F;
        label_draw(&label);
    }
    return 0;
}

#define GRID_MOVE_STEPS 30 // an enter or a leave
#define GRID_SLIDE_STEPS 60 // a leave and then an enter
#define ENTRY_MOVE_STEPS 10 // each entry's own move
#define ENTRY_MOVE_RATE (1.0F / ENTRY_MOVE_STEPS)
#define ENTRY_WAIT_STEPS 2 // from one entry's start to the next's
// how far the column nearest the side goes to leave, in pixels. each column
// further in goes GRID_COLUMN_SPACING more, so that all of them reach the same
// x. an enter reuses the distances, so its columns start at different x
#define ENTRY_DISTANCE 460

// @hack link: __forceinline keeps every call in viewer_grid_entry_slide in
// line where inline alone would let one stand
static __forceinline float slide_eased(float part)
{
    if (part > 1.0F) {
        part = 1.0F;
    } else if (part < 0.0F) {
        part = 0.0F;
    }
    float square = part * part;
    float fourth = square * square;
    return fourth;
}

// apply the transition to this entry and return its horizontal offset in
// pixels. sliding left moves entries off the left edge in list order and brings
// the next page in from the right. sliding right reverses direction and order.
// exit and entry use the first and second halves of a left slide.
//
// @hack link: keep the unused request so movie_page_step_draw passes it to
// viewer_grid_page_draw
int viewer_grid_entry_slide(Transition *transition, const PageRequest *request,
                            int index, Sprite *sprite)
{
    int offset = 0;
    switch (transition->kind) {
    case TRANSITION_ENTER: {
        unsigned int gone = GRID_SLIDE_STEPS - transition->remaining;
        if (gone >= index * ENTRY_WAIT_STEPS) {
            gone -= index * ENTRY_WAIT_STEPS;
            // @hack type: (short) casts narrow each offset. an int holds it
            // without them
            if (gone < GRID_MOVE_STEPS) {
                unsigned int distance =
                    index % GRID_COLUMNS * GRID_COLUMN_SPACING + ENTRY_DISTANCE;
                offset =
                    -(short)(slide_eased(gone * ENTRY_MOVE_RATE) * distance);
            } else {
                unsigned int distance =
                    index % GRID_COLUMNS * GRID_COLUMN_SPACING + ENTRY_DISTANCE;
                offset = (short)(slide_eased(1.0F - (gone - GRID_MOVE_STEPS) *
                                                        ENTRY_MOVE_RATE) *
                                 distance);
            }
        }
        break;
    }
    case TRANSITION_LEAVE: {
        unsigned int gone = GRID_MOVE_STEPS - transition->remaining;
        unsigned int distance =
            index % GRID_COLUMNS * GRID_COLUMN_SPACING + ENTRY_DISTANCE;
        if (gone >= index * ENTRY_WAIT_STEPS) {
            gone -= index * ENTRY_WAIT_STEPS;
            offset = -(short)(slide_eased(gone * ENTRY_MOVE_RATE) * distance);
        }
        break;
    }
    case VIEWER_GRID_SLIDE: {
        unsigned int gone = GRID_SLIDE_STEPS - transition->remaining;
        // @hack spelling: test the SLIDE_LEFT bit instead of comparing for
        // equality
        if (viewer_grid_slide & SLIDE_LEFT) {
            if (gone >= index * ENTRY_WAIT_STEPS) {
                gone -= index * ENTRY_WAIT_STEPS;
                if (gone < GRID_MOVE_STEPS) {
                    unsigned int distance =
                        index % GRID_COLUMNS * GRID_COLUMN_SPACING +
                        ENTRY_DISTANCE;
                    offset = -(short)(slide_eased(gone * ENTRY_MOVE_RATE) *
                                      distance);
                } else {
                    unsigned int distance =
                        index % GRID_COLUMNS * GRID_COLUMN_SPACING +
                        ENTRY_DISTANCE;
                    offset =
                        (short)(slide_eased(1.0F - (gone - GRID_MOVE_STEPS) *
                                                       ENTRY_MOVE_RATE) *
                                distance);
                }
            }
        } else {
            int from_last = VIEWER_PAGE_ENTRIES - 1 - index;
            if (gone >= from_last * ENTRY_WAIT_STEPS) {
                gone -= from_last * ENTRY_WAIT_STEPS;
                if (gone < GRID_MOVE_STEPS) {
                    unsigned int distance =
                        from_last % GRID_COLUMNS * GRID_COLUMN_SPACING +
                        ENTRY_DISTANCE;
                    offset =
                        (short)(slide_eased(gone * ENTRY_MOVE_RATE) * distance);
                } else {
                    unsigned int distance =
                        from_last % GRID_COLUMNS * GRID_COLUMN_SPACING +
                        ENTRY_DISTANCE;
                    offset =
                        -(short)(slide_eased(1.0F - (gone - GRID_MOVE_STEPS) *
                                                        ENTRY_MOVE_RATE) *
                                 distance);
                }
            }
        }
        break;
    }
    }
    sprite->x += offset;
    return offset;
}

// switch pages this many steps into the slide. on a full page the last three
// entries are still sliding out
#define SLIDE_PAGE_STEPS 25
#define SLIDE_BUSY_STEPS 30 // input delay during a slide
#define VIEWER_BANNER_INSET 130
#define VIEWER_BANNER_IMAGE 0x350

int viewer_grid_transition_step(Transition *transition, PageRequest *request)
{
    int result = 0;
    BannerImages images = {VIEWER_BANNER_IMAGE, BANNER_BACK_IMAGE,
                           BANNER_BESIDE_IMAGE, BANNER_EDGE_IMAGE,
                           BANNER_INNER_EDGE_IMAGE};
    switch (request->state) {
    case TRANSITION_ENTER:
        menu_banner_start(&images, VIEWER_BANNER_INSET);
        transition_stop(transition);
        // @hack redundant: steps cleared again after transition_stop
        transition->steps = 0;
        transition->kind = TRANSITION_ENTER;
        transition->remaining = GRID_MOVE_STEPS;
        item_slots_take(&request->page, CATALOG_VIEWER_PAGE, 0, 1);
        break;
    case TRANSITION_LEAVE:
        progress_state_fall(&menu_banner.progress.state);
        transition->kind = TRANSITION_LEAVE;
        // @bug logic: entry 11 needs 32 steps to leave. the move ends at 30.
        // on the last draw the entry is only four tenths of the way out,
        // centred at x 213
        transition->remaining = GRID_MOVE_STEPS;
        break;
    case VIEWER_GRID_SLIDE: {
        unread_438998 = 1;
        int pressed = pads[player_pads[0]].pressed;
        if (pressed & (PAD_LEFT_TRIGGER | PAD_LEFT_STICK_LEFT)) {
            viewer_grid_slide = SLIDE_LEFT;
        } else {
            viewer_grid_slide = SLIDE_RIGHT;
            if (pressed & PAD_LEFT) {
                viewer_grid_slide = SLIDE_LEFT;
            }
        }
        transition->kind = VIEWER_GRID_SLIDE;
        transition->remaining = GRID_SLIDE_STEPS;
        transition->wait = SLIDE_PAGE_STEPS;
        transition->busy_steps = SLIDE_BUSY_STEPS;
        // nothing reads the grid's second fade
        transition->second_fade_on = 1;
        transition->second_fade_steps = 20;
        break;
    }
    }
    transition->steps++;
    switch (transition->kind) {
    case TRANSITION_ENTER: {
        // keep the enter transition at its start until pictures for
        // the page load
        //
        // @hack type: 2U makes the steps bound unsigned, unlike steps < 2
        if (transition->steps < 2U || load_queue_busy()) {
            transition->remaining = GRID_MOVE_STEPS;
        }
        unsigned int elapsed = GRID_MOVE_STEPS - transition->remaining;
        transition->progress = elapsed * (1.0F / GRID_MOVE_STEPS);
        transition->fade = 1.0F - TRANSITION_FRACTION(elapsed);
        transition->fade = transition->fade > 1.0F ? 1.0F : transition->fade;
        transition->fade = transition->fade < 0.0F ? 0.0F : transition->fade;
        transition->fade_other = 1.0F - transition->fade;
        result = 1;
        break;
    }
    case TRANSITION_LEAVE: {
        unsigned int elapsed = GRID_MOVE_STEPS - transition->remaining;
        transition->progress = elapsed * (1.0F / GRID_MOVE_STEPS);
        transition->fade = TRANSITION_FRACTION(elapsed);
        transition->fade = transition->fade > 1.0F ? 1.0F : transition->fade;
        transition->fade = transition->fade < 0.0F ? 0.0F : transition->fade;
        transition->fade_other = 1.0F - transition->fade;
        result = 1;
        break;
    }
    case VIEWER_GRID_SLIDE:
        // the slide's progress runs from 0 to 2, and nothing reads it
        transition->progress = (GRID_SLIDE_STEPS - transition->remaining) *
                               (1.0F / GRID_MOVE_STEPS);
        transition->fade = 0.0F;
        transition->fade_other = 1.0F;
        if (transition->wait-- == 0) {
            item_slots_take(&request->page, CATALOG_VIEWER_PAGE, 0, 1);
            viewer_grid_page = request->page;
            viewer_grid_cursor = request->caption_index;
        }
        if (transition->busy_steps != 0) {
            transition->busy_steps--;
            result = 1;
        } else {
            // @hack redundant: result cleared, which it is already
            result = 0;
        }
        break;
    default:
        viewer_grid_page = request->page;
        viewer_grid_cursor = request->caption_index;
        viewer_grid_slide = 0;
        break;
    }
    if (transition->kind == 0) {
        return result;
    }
    if (transition->remaining != 0) {
        transition->remaining--;
        return result;
    }
    // a leave that is over keeps its kind and its fade, so the entries stay
    // where it left them and the cursor and the number stay hidden
    if (transition->kind != TRANSITION_LEAVE) {
        transition_stop(transition);
    } else {
        transition->steps = 0;
    }
    return 0;
}
