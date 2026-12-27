#pragma once
#include "way.h"

struct Vector;

// The game's one camera while he is away. One shot is planned as a step leaves,
// and flown until he is there. The camera travels with him, so that he comes
// back at the same place in the picture, and it rests before he is seen.
//
// The shot is written into the game's rig before the rig's own step. So the
// game's easing, limits, walls, requests and cuts still have the last word, and
// there is nothing to hand back.
namespace ngb::flash
{
// Whether it follows the player in its usual way. A fixed camera, a script and
// the first person are left alone.
bool view_follows();
// Plan the way of the camera from where the game keeps him to where he will
// land, with the place of the opponent, if there is one, the height of his head
// at the end, and how far his jump takes him up from there. Return false if the
// stage leaves no way. The game keeps its view until he is placed.
bool view_shot_plan(const Place &from, const Landing &to, const Place *foe,
                    float head, float climb = 0);
// Put the camera where the shot has it at this age, and the point that it
// follows with it. The game also asks in a pause, with the same age each time,
// and gets the same answer. Once he is there himself this does nothing.
void view_shot_fly(Vector &point, int age);
// What the last plan chose. The ways are those of numbers.h.
struct ShotChoice {
    bool clear; // the camera can follow the planned path
    bool frames; // the opponent too, if there is one
    float turn; // degrees about him
    float share; // of its distance
    float rise; // metres
};
const ShotChoice &view_shot_choice();
// Ask after the camera's step while a stick is held that aimed, so that it goes
// on meaning what it meant in the picture of the press.
void view_keep_stick(int age);
// Whether he would be well inside the picture with his feet there.
bool view_holds(const Place &feet);
// Whether it cut on its last step.
bool view_cut();
// The game can lay the last picture over the next one, as a trail. After a cut
// that shows another view, so leave it out of this picture.
void view_drop_trail();
// Whether the point that it follows on him and his head were in its last
// picture, with his feet there.
bool view_sees(const Place &feet);
// Frame him anew on its next step, as the game does when it hands him over.
void view_restart();
} // namespace ngb::flash
