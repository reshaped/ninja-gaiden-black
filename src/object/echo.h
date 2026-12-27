// echoes grow and fade copies of object meshes at a contact point. the object
// state owns the echoes. other features use the first echo in that state.
// without one, only the two start features run
#ifndef OBJECT_ECHO_H
#define OBJECT_ECHO_H

#include "math/matrix.h"

struct ObjectState;

#define ECHOES 16

// one echo. it runs while its age is below its life
struct Echo {
    float position[4]; // in the world
    unsigned int age; // in steps
    unsigned int life; // in steps
    int used;
    ObjectState *state; // the state that holds it
    Matrix rotation; // turns and scales the copies, before the object's turn
};

extern Echo echoes[ECHOES];

// shared by both echo start features
struct EchoStartFeature {
    int kind;
    float scale; // of the effect, and of a strike's echo
    // the unit whose touch starts the echo
    int touch_family;
    int touch_kind;
};

// take a free echo if available. releasing an echo early preserves its age for
// the next object. a second allocation gives the same state two echoes
int *echo_feature_take(int index, int *feature);
int *echo_feature_release(int index, int *feature);
// age the echo a step, unless world_paused is set
int *echo_feature_step(int index, int *feature);
// draw the echo while it runs, as copies of meshes from the feature's list:
// one, or two where saved_game.tournament is above 2
int *echo_feature_queue(int index, int *feature);

// all objects share one cooldown for both echo triggers. a matching touch
// starts it immediately. a strike must also hit the object along the trace. the
// cooldown lasts one frame per echo step, even if the object has no echo
// allocated. while it runs, both triggers skip contact checks and decrement the
// shared timer at most once per frame

// start the echo for 140 steps, with an EFFECT_RIPPLE_LONG, on the plane z = 0
// of the object's space, at the point nearest the player's Unit.points[1]. a
// SOBJ_GL_IDR06 to SOBJ_GL_IDR09, or a SOBJ_GL_MDOOR01 to SOBJ_GL_MDOOR04,
// starts a sound there too
int *echo_feature_start_on_touch(int index, int *feature);
// trace twice the touch direction from the player's Unit.points[0]. if the
// first hit is this object, play a sound and start a 30-step echo there. its
// rotation faces back along the trace before the object's turn is applied. skip
// EFFECT_RIPPLE_SHORT during screen capture or when CPU or GPU time reaches 95%
// of a frame
int *echo_feature_start_at_strike(int index, int *feature);

#endif
