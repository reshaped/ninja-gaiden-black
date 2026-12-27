#pragma once

namespace ngb
{
// The original game lets Start skip a movie or a scene only if this profile has
// seen it to its end, and a movie only after its first three seconds. With this
// Start skips either as soon as it runs. Set it before the game starts.
inline bool skips_unseen;
// The app goes straight to the opening movie. Options still has the warning.
inline bool skip_startup_warning;
} // namespace ngb
