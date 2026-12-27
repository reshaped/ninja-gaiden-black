// the panel slides in from the left and shows the total, streak bonus, defeat
// bonus and time bonus. reactions and blows accumulate in separate tallies
// until their points are added to the score
#ifndef HUD_SCORE_PANEL_H
#define HUD_SCORE_PANEL_H

// ScorePanel.state and ScorePanel.request
enum ScorePanelState {
    SCORE_PANEL_HIDDEN,
    SCORE_PANEL_SLIDING_IN,
    SCORE_PANEL_ROWS_IN, // the bonuses' rows fade in
    SCORE_PANEL_AT_REST,
    SCORE_PANEL_COUNTING_STREAK, // pays the streak's bonus, as a streak ends
    // pays every row's bonus and reaction_score, as a level ends by
    // LEVEL_REQUEST_END_COUNTED. the defeats' bonus is multiplied by
    // tally_bonus_scale
    SCORE_PANEL_COUNTING_TIMED,
    // pays every row's bonus but the time's, and reaction_score, as a level
    // ends by LEVEL_REQUEST_END
    SCORE_PANEL_COUNTING,
    SCORE_PANEL_SLIDING_OUT
};

// duration of each state in steps
#define SCORE_FADE_STEPS 15 // a slide, or the rows' fade in
#define SCORE_STREAK_STEPS 155 // SCORE_PANEL_COUNTING_STREAK
#define SCORE_COUNTING_STEPS 180 // either other counting state

#define SCORE_SLIDE_DISTANCE 250 // how far the panel slides, in pixels

// the panel's rows. each but the total is a bonus
enum ScoreRow {
    SCORE_ROW_TOTAL,
    SCORE_ROW_STREAK,
    SCORE_ROW_DEFEATS,
    SCORE_ROW_TIME
};
#define SCORE_ROWS 4

// the steps of a counting state at which it pays each bonus
#define SCORE_STREAK_ADD_AT 95
#define SCORE_DEFEATS_ADD_AT 100
#define SCORE_TIME_ADD_AT 105
// the step that pays reaction_score. tally_scoring_timeline.add_at holds it
#define REACTION_SCORE_ADD_AT 110

// the lengths of a tally's two phases
#define TALLY_COUNTING_STEPS 60
#define TALLY_SCORING_STEPS 165

struct ScorePanel {
    short x; // its offset from its place, in pixels
    unsigned short request; // the state to start next, or SCORE_PANEL_HIDDEN
    unsigned short state; // a ScorePanelState
    unsigned short unk_6; // only ever set to 0, and read nowhere
    unsigned short steps_left; // until state ends
    unsigned short queued; // the state to request as this one ends, or 0
    unsigned short time_row_request; // always 0
    // SCORE_PANEL_AT_REST to show the time's row with the others. 0 shows that
    // row only for a time bonus or on an online map
    unsigned short time_row_state;
    unsigned short time_row_steps_left; // until time_row_state ends
    unsigned int amounts[SCORE_ROWS]; // the bonuses to pay. the total's is 0
    int reaction_score; // reaction_tally's score, to pay with the bonuses
    unsigned int unk_28; // only ever set to 0, and read nowhere
    float progress; // how far state has gone, 0 to 1. some states ease it
    float level; // the panel's alpha, 0 to 1
    float count_fade[SCORE_ROWS]; // the alpha of each row's count, 0 to 1
    float row_fade[SCORE_ROWS]; // the alpha of each label, icon and bar
    // 1 if the camera saw a foe at the last foe_next_is_seen (contact/mark.h),
    // else 0. once a running level has a 1, it stays. a 1 brings in the rows,
    // and shows blow_tally's row and reaction_tally's glow
    int foe_seen;
};

// one phase of a tally
struct TallyPhase {
    unsigned short running; // 1 while it runs, else 0
    unsigned short steps; // the steps since it started
};

// the first reaction or blow starts a count. at tally_counting_timeline.add_at
// the panel pays for all hits counted so far. later hits wait for the next
// phase.
//
// at level end, reaction_tally pays all pending counts together. blow_tally
// does so only if the panel is hidden or sliding out
struct Tally {
    struct TallyPhase counting;
    struct TallyPhase scoring; // score's glow fades out on the total
    unsigned short count; // what the counting phase pays
    unsigned short pending;
    // the bonus for the unpaid counts, as tally_score or tally_settle last set
    // it. only a scoring phase's end clears it
    unsigned int score;
};

// show the part only when from < step < to
struct StepSpan {
    unsigned int from;
    unsigned int to;
};

// what a tally shows in a phase, and when
struct TallyTimeline {
    struct StepSpan label;
    struct StepSpan label_fade; // the label fades out
    struct StepSpan value;
    struct StepSpan value_rise; // the value moves up
    struct StepSpan mark; // the flash over the value
    struct StepSpan glow; // the glow on the total, which fades out
    // payment step within the phase. tally_scoring_timeline counts from the
    // start of the panel counting state and pays reaction_score here
    unsigned int add_at;
};

extern struct TallyTimeline tally_counting_timeline;
extern struct TallyTimeline tally_scoring_timeline;
extern struct ScorePanel score_panel;
// reaction_tally_bonus's counts (game/score.h), at REACTION_TALLY_SCALE each
extern struct Tally reaction_tally;
#define REACTION_TALLY_SCALE 1000
// the counts of blow_tally_bonus_2000 and blow_tally_bonus_5000. each is paid
// at blow_tally_scale, which the last count set
extern struct Tally blow_tally;
extern unsigned int blow_tally_scale;
extern unsigned short unread_8db730; // 2 from a count of reaction_tally
extern unsigned short unread_8db744; // 2 from a count of blow_tally

// clear the panel, dropping both tallies' unpaid counts, ask it to slide in,
// and lower combo_level to 0. it does nothing unless the panel is hidden and
// the HUD is drawn
void score_panel_show(void);
// ask the panel to slide out, and raise combo_level to 1. it does nothing while
// the panel is hidden or slides, or while the HUD isn't drawn
void score_panel_hide(void);
// add a count to reaction_tally
void reaction_tally_count(void);
// add a count to blow_tally, and make scale the price of all its counts
void blow_tally_count(unsigned int scale);
// add a count to tally, starting its counting phase if it isn't running
void tally_count(struct Tally *tally);
// set tally's score to REACTION_TALLY_SCALE for each unpaid count, for the
// caller to pay. a score above 0 starts the scoring phase. while that phase
// runs, the call does nothing
void tally_score(struct Tally *tally);
// end both phases and set the score to pending times scale for the caller to
// award. pending stays unchanged, so those counts can pay again
void tally_settle(struct Tally *tally, unsigned int scale);
// clear the queued state and award its row bonuses. a queued level end also
// awards both stored tally scores, even if already paid, then clears
// reaction_score. pending counts survive the flush
void score_panel_flush(void);
// settle the current state when play ends. hide a panel already sliding out and
// leave other visible panels at rest.
//
// settling drops queued bonuses and any bonus due on this exact step.
// reaction_score follows the opposite rule and pays only at
// REACTION_SCORE_ADD_AT
void score_panel_settle(void);
// hide the panel, dropping its amounts and both tallies' counts. reaction_score
// and foe_seen are kept
void score_panel_clear(void);
// clear as score_panel_clear does, but the time's row shows with the others
void score_panel_clear_showing_time_row(void);
// put the panel at rest with only the total's row, dropping its amounts and
// both tallies' counts
void score_panel_rest(void);
// request the next state as a level changes or a streak ends. pay the streak
// bonus immediately if the panel cannot count it. ending a level while the
// panel is hidden or sliding out pays every bonus immediately
void score_panel_track(void);
// advance the panel and both tallies by a step, paying each bonus at its step.
// it does nothing while hud_shown is 0
void score_panel_step(void);
// draw the panel at hud_level. in a counting state the draw itself sets
// progress and count_fade, and as a level ends row_fade too
void score_panel_draw(void);
// queue a glow on the total, an amount or a tally's value, centred on (x, y)
void score_mark_queue(short x, short y, float scale_x, float scale_y,
                      float alpha);

// @hack link: direct stores to tally->scoring change score_panel_step and
// score_panel_track
inline void tally_phase_set(struct TallyPhase *phase, unsigned short running,
                            unsigned short steps)
{
    phase->running = running;
    phase->steps = steps;
}

// end tally's counting phase. the counts it has not paid become pending
inline void tally_close(struct Tally *tally)
{
    if (tally->counting.running == 1) {
        if (tally->counting.steps < tally_counting_timeline.add_at) {
            tally->pending += tally->count;
        }
        tally->counting.running = 0;
        tally->counting.steps = TALLY_COUNTING_STEPS;
    }
}

#endif
