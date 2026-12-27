// the questions asked at the end of play, over the logo and a black screen:
// the end question, and an offer made in three rounds. each has two answers.
// the first accepts, and the second declines.
//
// both draw the end prompt's images, which must be loaded for as long as either
// is drawn. prompt_file_load (map/end.cpp) loads them in place of play's
#ifndef MENU_END_PROMPT_H
#define MENU_END_PROMPT_H

#define QUESTION_NONE 0
#define QUESTION_SHOWING 1 // the logo shows
#define QUESTION_ASKING 2 // the pad turns the answer over and takes it
#define QUESTION_WAITING 3 // never set. a press declines
#define QUESTION_TAKEN 4 // the first answer: a white flash, then black
#define QUESTION_DECLINED 5 // the second: black

// to ask a question, set state to its first state and changed to 1, and clear
// the other fields
struct Question {
    unsigned int asked_steps; // since QUESTION_SHOWING ended
    int turned_steps; // since the answer last turned over
    int changed; // set as state changes, for its first step to act on
    // the steps left of the state. QUESTION_SHOWING can run past them
    unsigned short left;
    unsigned short state; // a QUESTION_
    unsigned short choice; // 0 for the first answer, 1 for the second
    char pad_12[2];
};

// the end question. start it at QUESTION_SHOWING. it asks once the screen's
// freeze has ended (screen/freeze.h)
extern Question end_question;

#define QUESTION_STEP_NONE 0 // no question is asked
#define QUESTION_STEP_RUNNING 1
#define QUESTION_STEP_TAKEN 2
#define QUESTION_STEP_DECLINED 3
// take a step of the end question and draw it. it returns a QUESTION_STEP_.
// QUESTION_STEP_TAKEN or QUESTION_STEP_DECLINED comes for one step, near the
// end of a fade to black. screen tint 0 holds the black until it is stopped
// (screen/tint.h)
int end_question_step_draw(void);

#define OFFER_ASKING 0
#define OFFER_WAITING 1 // a pause after each round taken
#define OFFER_ENDING 2 // a last text and voice, after the third round

// clear all fields before starting the offer. prompt.changed, prompt.left and
// prompt.state are never read
struct EndOffer {
    Question prompt; // asked_steps starts over with each round
    int state; // an OFFER_
    int round; // the round asked, from 0, and 3 once all are taken
    int wait; // the steps left of OFFER_WAITING
};
extern EndOffer end_offer;

#define OFFER_STEP_TAKEN 0 // every round was taken
#define OFFER_STEP_DECLINED 1 // a round was declined
#define OFFER_STEP_RUNNING 2
// take a step of the offer and draw it. it returns an OFFER_STEP_. with the
// voice and the texts both Japanese, it skips OFFER_ENDING
int end_offer_step_draw(void);

#endif
