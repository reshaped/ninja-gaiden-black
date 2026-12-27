#pragma once

namespace ngb
{
// Optional observation on the simulation thread, after a whole program
// runs and before the selector can clear its requests or try the next one.
// The program slot belongs to the live unit file. Do not retain it.
using TransitionObserver = void (*)(int common,
                                    const unsigned char *const *slot,
                                    unsigned short move);
inline thread_local TransitionObserver observe_transition;
} // namespace ngb
