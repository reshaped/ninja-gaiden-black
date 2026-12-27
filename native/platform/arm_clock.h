#pragma once

// Applied to recovered game objects only. The calendar is a device the game
// reads. Host libraries keep the system's time().
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif
time_t time(time_t *seconds) __asm("_ngb_game_time");
#ifdef __cplusplus
}
#endif
