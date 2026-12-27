// How far a route goes, and what the profile it starts from has already seen.
// CTest orders the runs that leave a profile before those that start from it.
#pragma once
#include <optional>

enum class RouteEnd {
    Stage,
    Entry,
    Restart,
    Controls,
    FlashStart,
    Menus,
    Trail,
    OnePress,
    Combo,
    Support,
    Fortress,
    SavePoint,
    Save,
    Retry,
    Quit,
    LinkStart,
    Session,
    FlashStep,
    FlashUnused,
    FlashAir,
    FlashCharge,
    FlashJump,
    FlashCamera,
    FlashInk,
    FlashVideo
};
extern RouteEnd route_end;
// The profile to mount and leave behind, or null for a disposable one.
extern const char *profile_path;

// The game lets Start skip a movie or a scene once its settings say that the
// player watched it. It writes those settings itself when a run restarts. These
// say what a run expects of its profile: that the opening movie and the entry
// scene were watched, and the scene at the end of the trail.
extern bool entry_seen, trail_seen;
// A profile that an earlier run kept. The run uses a copy.
extern const char *start_profile;
// Where to keep the profile once the run is over.
extern const char *kept_profile;
// Press a button in the startup movie, as a player who has seen it does.
extern bool skip_startup_movie;
// The only difficulty that the menus of a new profile offer.
inline constexpr unsigned char new_game_difficulty = 1;
// Synthetic. The difficulty to write over the one that New Game chose.
extern std::optional<unsigned char> synthetic_difficulty;
