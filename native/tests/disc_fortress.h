// What the steps through the fortress share with those that follow it.
#pragma once
#include <initializer_list>

namespace link_test
{
struct Point {
    float x, z;
};

int health();
void go(std::initializer_list<Point> way);
void idle(unsigned turns);
// Keep the next turn's picture for a person to look at. Each step shows three.
void show(const char *label);
// Some of what the game says waits for A.
void read_on();
// Use up one of an item on its page of the inventory.
void use_item(int item);
// Pick what B throws or shoots, on its page of the inventory.
void ready_projectile(int item);
// Pick the ninpo that Y and B cast, on its page of the inventory.
void ready_ninpo(int item);

// Load the save at the statue of the fortress.
void start_at_statue();
// Round the trapdoor, which is whole again, and out by the ramp, the walled
// yard and the front door.
void leave_fortress();
// Hop into the shaft that the player once kicked up, and drop from ledge to
// ledge into the valley.
void return_to_valley();
} // namespace link_test
