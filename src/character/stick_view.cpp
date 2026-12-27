#include "character/current.h"
#include "character/heading.h"
#include "character/input.h"
#include "character/state.h"
#include "game/pads.h"
#include "input/pad.h"

void current_stick_view_update(void)
{
    CharacterState *state = current_state;
    if (!state->input_on) {
        state->stick.heading = 0;
        state->stick.push_heading = 0;
        state->stick.length = 0;
        state->stick.band = STICK_REST;
        return;
    }
    int heading;
    int push_heading;
    unsigned short length;
    unsigned char band;
    if (state->pad < PAD_PORTS) {
        heading =
            current_stick_heading(&state->heading_space, state->view_mode);
        if (play_pads[state->pad].push) {
            int view_heading =
                matrix_view_heading(&state->body_space, state->view_mode);
            push_heading = play_pads[state->pad].push_angle + view_heading;
        } else {
            push_heading = heading;
        }
        length = play_pads[state->pad].stick_length;
        band = play_pads[state->pad].stick_length >= PAD_STICK_PUSHED
                   ? STICK_PUSHED
               : play_pads[state->pad].stick_length >= PAD_STICK_TILTED
                   ? STICK_TILTED
                   : STICK_REST;
    } else {
        heading = current_stand_in_heading(&state->heading_space);
        push_heading = heading;
        band = state->stand_in.stick_bands;
        length = band & STICK_PUSHED   ? PAD_STICK_PUSHED
                 : band & STICK_TILTED ? PAD_STICK_TILTED
                                       : 0;
    }
    state->stick.length = length;
    state->stick.heading = heading;
    state->stick.push_heading = push_heading;
    state->stick.band = band;
}
