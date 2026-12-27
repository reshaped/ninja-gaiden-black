// How a route walks and cuts. Each input comes from the live positions, the
// camera and the player's move. README.md says what a route may decide from.
#pragma once
#include <cmath>
#include <initializer_list>
#include <xinput.h>

// X, or Y where X would also open something in reach.
unsigned cut_button();
// Tilt toward a point. Walk the last meter, and let go for one turn when the
// camera cuts.
XINPUT_GAMEPAD head_for(float x, float z);
// Go to a point and stop there. False if the game took control away or two
// seconds of pushing brought the player no nearer. The recorded crossing runs
// all the way. A careful player heads for the point as above.
bool steer(float x, float z, bool careful = false);
// Let go until the player has stood still for a third of a second.
void settle();
// Go to a point and arrive there, or fail the test after six tries.
void walk(float x, float z, bool careful = false);
// Stand still in front of something, then lean toward it with X until the game
// takes control or shows a page. A press that ends as a cut may be tried again.
void use(float x, float z);
// A page of text holds the world until A. The player can keep control behind
// it.
bool page_open();
// Wait until the game gives control back.
void wait_control();
// How to answer once the guard has stopped a blow or none came.
struct Cuts {
    unsigned first = 2; // of them with X, the rest with Y
    unsigned count = 4;
    unsigned apart = 14; // in turns
    unsigned post = 600; // turns alone before the player goes after them
    float floor = -INFINITY; // a player who falls below it has left the fight
};
// Fight from a post until the game spends the event. False if the player fell
// below the floor of the fight first.
bool defeat(unsigned event, float x, float z, const Cuts &cuts = {});
// What must hold whenever the game hands the player back.
void check_standing(const char *label, unsigned stage, unsigned room,
                    unsigned map = 0);
void check_events(std::initializer_list<unsigned> spent,
                  std::initializer_list<unsigned> waiting);
