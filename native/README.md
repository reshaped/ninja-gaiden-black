# Mac port

The Mac app starts the [Xbox game engine](../ENGINE.md) at `xbox_main`.
The game polls the controllers, runs its tasks and submits Direct3D draws.
The port collects those draws into a frame for Metal.

[Playing on a Mac](PLAYING.md) covers installation, controls and saves.

| Area | Source | Tests |
|---|---|---|
| App and input | `app/`, `mac/` | [Window and controllers](#the-app-and-its-window) |
| Tasks | `platform/fiber.cpp` | [Tasks and scenes](#tasks-and-scenes-without-a-disc) |
| Disc files | `content/` | [Local data checks](#local-data-checks) |
| Audio | `sound/`, `platform/sound_device.cpp` | [Sound](#sound) |
| Graphics | `platform/source_frame.cpp`, `frame/`, `metal/` | [Metal readback](#read-back-a-live-encounter-on-metal) |
| Saves | `platform/profile.cpp` | [Save, load and continue](#save-load-and-continue) |
| Gameplay | `../src/` | [New Game](#connected-new-game-run) and [Chapters 1 and 2](#play-on-through-the-fortress) |
| Flash Step | `flash_step/` | [Flash Step](#flash-step) |

## Build and test

On an Apple silicon Mac with macOS 15 or later, install the Xcode command
line tools and Python 3.9 or later. Run `brew install cmake ninja boost`
for CMake 3.24 or later, Ninja and Boost.Context.

Run the disc-free tests from the repository root.

```sh
(for config in Debug Release; do
    dir="build/check-$config"
    cmake -S native -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE="$config" \
        -DCMAKE_PREFIX_PATH="$(brew --prefix boost)" || exit 1
    cmake --build "$dir" || exit 1
    for target in source_task source_scene_request source_scene source_profile; do
        python3 native/tests/check_source.py "$dir" "$target" || exit 1
    done
    ctest --test-dir "$dir" --no-tests=error --verbose || exit 1
done)
```

Both configurations compile the app, session, archive devices, movie
decoder, window and drawing code. Warnings in the port fail the build.
The Xbox sources produce warnings with Clang. Use
`-DCMAKE_COMPILE_WARNING_AS_ERROR=OFF` to try a newer compiler.

`source_capture` passes synthetic commands through the drawing code and
checks the resulting frame and visibility tests without a GPU. Device
tests skip when the hardware is unavailable.

For the full build, [extract your disc](../README.md#play-on-a-mac) to
`~/Games/NGB/disc`. The following commands build the app and tests, then
run the title screen test.

```sh
cmake -S native -B build/source-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$(brew --prefix boost)" \
    -DNGB_DISC_ROOT="$HOME/Games/NGB/disc"
cmake --build build/source-release
ctest --test-dir build/source-release -R source_title --output-on-failure
```

Omit `-R source_title` to run the full suite. Use `build/source-debug` for
the Debug build with the disc.

Add the test program to your path for the examples below. CTest writes
profiles such as `trail.sqlite` in the same directory.

```sh
export PATH="$PWD/build/source-release:$PATH"
```

## Tasks and scenes without a disc

`source_task` links the game's scheduler, task storage, hold and release
functions and `partition_open_wait`. Boost.Context supplies a guarded
stack for each task. The test controls I/O completion and counts pad
polls. `check_source.py` checks the Ninja dependencies and the object
that supplies each symbol in the arm64 link map.

| Step | Expected behavior |
|---|---|
| 1 | Slot 1 starts slots 0 and 2 and requests a file. Slot 2 runs. |
| 2 | Slot 0 runs. Slot 1 checks the pending request again. |
| 3 | The file is ready, but slot 1 is on hold. |
| 4 | Slot 1 resumes with its local value intact and waits two steps. |
| 5 | Another hold freezes the countdown. |
| 6 and 7 | The scheduler polls the pad once more between steps. Slot 1 exits on step 7. |

A second case cancels the suspended call and reuses its slot. The old
caller must never return. `source_task_failure` checks that an uncaught
exception on resume stops execution on the task's own stack. Both
builds keep assertions enabled.

`source_scene_request` checks the interval between a request and the
first turn of slot 2, including a script above 4 GiB. Only this test
links the observer.

`source_scene` runs the game's cutscene interpreter with an in-memory
script. It checks the HUD, viewing history, shadow surface and the next
turn of the map task. The Xbox rule applies here. Start skips a scene
only after the player has seen it. A 60-step `task_yield` increments
play time once on return. `task_leave` leaves it unchanged.

The build lists the game's dependencies in [world.txt](world.txt).
The Xbox build generates placeholder tables. The test fills in a command
size, linear texture formats and a shadow texture description.
Unexpected device calls fail the test.

A second fixture enters the map loop after startup. Two actions in one
event set a flag and request a scene. Later events read the result on
the next eligible map turn. With a delayed load the game requests one
sector and the test device reports two busy polls. The test checks the
destination address, file registration and loading screen.

An open menu keeps the play task in slot 4 on hold. The input queue
distinguishes a held button at reset, a press during loading and a new
press on the next map turn. This test uses an empty roster.

A snapshot restore can suspend the interpreter inside a command. On
return it must restore the event and run the next HUD command. A second
case exercises the path that skips the wait. With a disc,
`source_restore_pair` takes these two commands from `SCENE_YASIKI_AYANE`.
The HUD stays hidden through both yields. The map, surrounding commands
and load timing remain synthetic.

## Local data checks

Set `NGB_DISC_ROOT` to the extracted North American disc when configuring
CMake. Clang's i686 Windows target supplies the Xbox type layouts. The
build checks initializers against the disc and resolves references by
name before generating arm64 tables. It uses the [Visual C++ headers](../TOOLCHAIN.md#the-compiler).

Keep the build directory private. This includes the generated tables,
binaries, link maps, captures, profiles, logs and `.observed` files.

`content_corpus` reads scripts and maps independently of gameplay.
Add `--details` after the disc path for a tab-separated row per command.

Run `source_disc /path/to/extracted/disc` to check scene selectors,
command sizes, map lighting, fog, camera files, archive members and
events. The following options exercise individual loaders.

| Option | Checks |
|---|---|
| `--models` | Mesh, XPR, cloth and shape loaders, writable vertices on alternating frames, texture animations and resource cleanup |
| `--motion` | List offsets, terminators, key sets, camera requests, transition order, reactions, object rules and particle swarms |
| `--groups` | Repeated setup preserves its cursor and counter. Unloading the file releases the group. |
| `--records` | Swarms and water blocks match their packed records. |
| `--pieces` | Each map owns native copies of its stage pieces. Check every word, alias and link against the 32-bit records. |
| `--banks` | Sample rates, lengths, optional parameters, loop bounds and rejection of invalid offsets and sizes |

Three weather types have no examples on disc. The port stops and
identifies the record if a handler requests one.

Nine event files use `0x82000052` or `0x82000054` for `EVENT_ACTIONS`.
The game expects `0x82000056`. In 71 events the search reaches the end
of the file. The loader must stop there. `source_synthetic_events` tests
all seven maps that reference these files.

The test also tracks the two map buffers through scenes requested by
events, demos and the offer after three defeats. On return from a
campaign scene, one buffer must still contain the player's map.
Otherwise `play_snapshot_restore` uses the wrong file. One unrequested
scene can do this. Four scenes outside the campaign restore a snapshot
they never took. The test counts these separately.

The default check and the bank, motion, group, piece and record checks
use `directory_load` without booting the game. `source_archive_pieces`
opens an archive by name. Model checks need the memory pools created by
`game_systems_init`, so they run after boot and before the title loads
its first model.

Gameplay tests start at `xbox_main`. `source_disc_parts` checks the test
objects for direct calls into startup, map setup and play, and writes
to game state. `tests/check_entry.py` lists the permitted references by
test and rejects unused exceptions. To repeat the checks, run
`python3 native/tests/check_source.py build/source-debug source_disc`.

## Sound

The game streams music and movie audio through ADX. Each player fills
a ring of 16-bit stereo samples. Effects play from Xbox ADPCM banks in
game memory. `ngb::listen` receives 800 or 801 stereo frames at 48 kHz
per vertical blank.

| Audio | Buffer | Playback |
|---|---|---|
| Streams | `platform/stream_buffer.cpp` | `sound/ring.cpp` |
| Sound banks | `platform/bank_buffer.cpp` | `sound/clip.cpp` |
| Movies | `platform/movie_sound.cpp` | `sound/movie.cpp` |
| Mac output | `sound/output_queue.cpp` | `mac/audio.mm` |

Movie audio starts with the first frame. Before playback,
`sound/movie.cpp` indexes the video in chunks of up to 1 MiB. It keeps
the start of the video in the decoder's scratch buffer to avoid a second
read. `platform/movie_sound.cpp` primes the audio ring.

### Output timing

Only an interactive window opens an audio device. The output thread
follows the Mac's current output. If the device disappears, it retries
every two seconds while the game continues in silence.

The game and device run on different clocks. `OutputQueue` keeps about
43 ms of audio in reserve because the game can deliver two vertical
blanks together. Playback varies by up to 0.5% to maintain that reserve.
Device requests above 512 frames add latency, up to the 4,096-frame cap.
A MacBook Pro's speakers reported another 14 ms. That puts the estimated
latency around 55 ms before any wireless delay.

The queue tolerates about 18 ms of extra delay at 60 fps or 10 ms at
30 fps. A longer stall can leave a gap. The queue fades out over the
last 5 ms of audio, waits for the reserve to refill and fades back in.
Increasing `OutputQueue::reserve` covers longer stalls at the cost of
latency. If the device stops requesting samples, the queue fades out
and drops the backlog.

At startup the queue can pad the start of a large request with silence
to preserve the first sample. At shutdown the device drains the queue.

### Stereo mix

The port uses the DirectSound code in `sdk/dsound` to calculate
attenuation and pitch. `platform/sound_device.cpp` implements the
device calls. A hardware register access stops the run.

The game reads playback position at the sample's original rate. The
mixer uses DirectSound's pitch, rounded to 1/4096 of an octave. Rounding
accounts for less than 0.01% drift. Moving sources can also change pitch.

Bank playback, filters and room effects advance even with no listener.
A listener adds the streams and mixes the result. The port accepts the
two front channels and the low-frequency effects channel. Mono sources
can also use the center, crosstalk and I3DL2 channels. Positional streams
and unsupported channel assignments stop the run.

Movies send an additional copy of their audio to the low-frequency
channel at −12 dB. Positional sounds send it at full level. The port
omits that channel and logs the omission once per session. The Xbox
stereo encoder's treatment of it is unknown.

The following choices apply to the Mac mix.

- Interpolate linearly between samples. Clip to 16 bits once, at the end.
- Route entry *n* to channel *n* modulo two. Repeated contributions add.
  Movies list their front channels twice, a gain of 6 dB.
- Halve the signal for each step of headroom. Send the center channel
  to both sides at −3 dB.
- Pan positional sounds by the sine of the source angle. A sound directly
  ahead, behind or above has the same balance. Center unpositioned sounds.
- Apply the mono low-pass filter once per sample frame. Changes in
  filtering, volume and position take effect at the next vertical blank.
- Start each new room with silent reverb. `sound/reverb.cpp` uses the
  game's levels, delays, decay, high-frequency decay ratio, diffusion and
  density. The Xbox uses its own DSP programs for reverb and spatial audio.

### Audio tests

`stream_buffer` and `bank_buffer` compare samples with hand calculations.
`output_queue` follows a tone through simulated clock drift and stalls.
`audio_output` uses an in-memory device to test switching, disconnects
and shutdown. `source_window` measures how often the queue can supply
a simulated device during a session. These tests leave the balance,
reverb, positioning and latency against an Xbox unverified.

`source_disc … --streams` exercises loops, volume, pause, slow reads and
read failures with synthetic samples. It then compares every disc stream
and movie channel with an independent decoder. The comparison accounts
for ADX dropping up to 31 trailing samples. In three streams the last
block wraps around the 8,192-sample ring and overwrites 16 unread samples.
`--banks` checks every clip to the end and each loop twice.

Set `NGB_TEST_SOUND=1` to verify the mix on every vertical blank. The
test accounts for the game's angle estimates, which can differ by four
degrees between multiples of 45°. It reports start and end times, levels,
channel balance and a sample digest. `tests/traces.py` reads the
`name=value` fields. Set `NGB_TEST_STREAMS=1` for stream and buffer
positions, loop counts and status after every blank.

The `source_sound_` tests compare traces with and without a listener.
The options, menus and combo tests also check which sounds play, when
they end and their level and balance. Keep the expectations in
`tests/check_sound.py` in sync with intended changes.

## Replay a test

A slow read can change a fight. The game draws random numbers while
it waits for a file, so a few extra frames can change an enemy's next move.
Fix the clock and the length of each read to repeat a run.

```sh
NGB_TEST_READ_POLLS=2 build/source-release/source_disc "$HOME/Games/NGB/disc" --connected
```

| Variable | Effect |
|---|---|
| `NGB_TEST_CLOCK=1127174400` | Set the start time in seconds since 1970. This is the default for `source_scene` and `source_disc`. |
| `NGB_TEST_READ_POLLS=2` | Report each read as busy twice, then wait for the worker and complete it on the third poll. |
| `NGB_TEST_READ_SEED=1` | Vary the delay from zero to `NGB_TEST_READ_POLLS` busy polls. Reuse the seed to repeat the sequence. |
| `NGB_TEST_PICTURES=1` | Build a frame on every turn. Use `3` to build it three times and compare the copies. |
| `NGB_TEST_DRAWN=1` | Also render on the GPU to get the game's lighting feedback. |
| `NGB_TEST_TRACE=5` | Print a trace to standard error every fifth turn. |

The test clock advances with vertical blanks. The game reads it at
startup to seed the random number generator. Events in 24 map files
also check the time of day. Tests use UTC. A `--window` session uses
the Mac's clock and real read times.

With a fixed poll count, a read that stalls for four seconds stops the
run and reports the archive, member and sector. With real timing the
device reports a pending read after ten seconds and keeps waiting.

`source_read_seed` compares the opening frames twice with one seed
and once with another. Try several seeds at 60 polls to exercise the
recorded climb. At 120 polls most runs miss the climb because the
recording continues during a loading pause.

`source_connected` uses real read times. `source_connected_replay`
uses two busy polls per read. `source_connected_pictures` compares
traces with and without frame capture. It also checks skipped and
approximated draws against `tests/check_pictures.py`. CTest omits this
test in Debug because capturing the install screen can exceed the
one-minute limit.

### Scripted input

On the way to the save statue, the script steers by position, camera
angle, movement, player control and the state of nearby enemies, doors
and chests. It reads health to tell whether an attack landed and checks
the player's support and height to tell when a jump ended.

The script also reads internal state to time a few inputs. It checks
events at fights, breakable walls and braziers, presses Start when a
scene accepts it and waits for the last stage and scene of the climb
to load. At menus it waits for the relevant prompt or task.

The script can retry a walk six times and an interaction eight times.
X can start a sword swing when Ryu is just out of reach of a door.
Jumps, kicks and test assertions get one attempt each. Check the retry
counts in the log when a route slows down.

## Xbox arithmetic

The Xbox game sets x87 precision to 24 bits. Addition, multiplication
and square roots round even when the operands are doubles. Sines and
arc tangents can stay in extended precision until the next operation.
The port uses `platform/arm_math.h` to keep those results in a double.

Use the macros in `src/math/` when changing shared game code.

| Operation | Macro | Why |
|---|---|---|
| Intermediate arithmetic | `FLOAT_STEP` | Round each operation in a longer expression. |
| Cast to float within an expression | `FLOAT_UNROUNDED` | The Xbox compiler can omit the cast until a store. |
| Float to unsigned | `FLOAT_WORD`, `FLOAT_WORD_SCALE` for `*=` | A negative value keeps its low bits on Xbox. On arm64 it becomes zero. |
| Division by a constant | `FLOAT_QUOTIENT`, `FLOAT_DIVIDE` for `/=` | Multiply by the rounded reciprocal. Powers of two divide exactly. |

A local variable or an inline return can still round a result the Xbox
kept in a register. See `camera_follow_turn_to_aim_target` and
`first_person_move`. Keep ordinary casts to signed short.

`source_scene` compares math results with values calculated from the
original instructions. `check_source.py` checks game objects for
`-fwrapv`, calls to Mac float functions and direct float-to-unsigned
conversions. Run it in Debug. Optimization can hide a conversion.
Check constant division by hand.

Release builds zero uninitialized locals. Debug builds use patterns
that can expose an invalid read. Check what the Xbox left on the stack,
document any assumption at the read and add a case to
`tests/unset_values.cpp`. Neither build detects every dangling pointer
to a local.

## Compare two runs

Each trace records the turn, vertical blanks, CPU and GPU load, random
seed, player position and hashes of units, poses, character records,
events and pending loads. It omits pointers, particles, colors and
`character_states`, including pending blows and input decisions. It
also omits the unused fourth component of contact normals and directions.

`source_builds_connected` and `source_builds_attract` compare every
turn in Debug and Release. CTest looks beside the Release directory for
a matching Debug build (`source-release` pairs with `source-debug`).
Set `-DNGB_DEBUG_BUILD=/path/to/build` to override it. Without a Debug
`source_disc` these tests skip.

To compare another route, run the script directly. It prints both
source paths and revisions, then updates both builds. For separate
checkouts add `--allow-different-sources` before the build paths.

```sh
python3 native/tests/compare_builds.py build/source-release build/source-debug \
    /path/to/extracted/disc --title
```

## When a run stops

`source_scene`, `source_profile` and `source_disc` print a report to
standard error and exit with status 70 on an unsupported device call,
assertion failure, uncaught exception, abort or memory fault. Here's
an example from the synthetic `source_stops` test.

```text
Unexpected device call __Z26D3DDevice_SetFlickerFilterj
The game was in task 4, (anonymous namespace)::stopping_task(), turn 41, step 1
Mode 5, map 7, stage 28, scene 3, published script offset 0x4
Last device operation: read of file 915
  unexpected_device_call + 48
  (anonymous namespace)::call_device() + 16
  (anonymous namespace)::stopping_task() + 180
```

A scene can reset the turn counter. The step counter keeps advancing.
The script offset records where the interpreter last left its loop,
which can precede the failing command. For memory faults the report
starts with the signal and address.

The backtrace starts on the failing thread. If Metal fails on its own
queue, the task and scene describe the suspended game thread. Execution
usually stops before destructors run. An exception escaping a destructor
or `noexcept` function can unwind to that boundary first. Use
`breakpoint set -E c++` in LLDB to stop at the throw.

Look in the temporary directory for the profile after an unexpected
stop. Tests that trigger failures deliberately clean up their profiles.
`source_stops` isolates each failure in a process. `source_disc_stops`
exercises failures after boot and `source_profile_stops` stops after a
profile write.

## Synthetic starts

To exercise a map before a route reaches it, list the available starts
for difficulty 1 and pick one. The second command takes a difficulty,
chapter, map, stage and entrance.

```sh
source_disc /path/to/extracted/disc --synthetic-starts 1
source_disc /path/to/extracted/disc --synthetic-start 1 4 7 none 0
```

The test plays through New Game, then overrides the starting location,
difficulty and viewing history after `play_begin`. The game loads the
map through `map_change`. Only tests that declare a synthetic start
can make these changes.

| Kind | Starting point |
|---|---|
| default | The map's default stage (`none`) and first entrance |
| link | The stage and numbered entrance in a chapter link |
| crossing | A link without an entrance (`none`). Use the first entrance on the map. |
| saved | A save event's stage and position (`saved`) |
| listed | Any listed stage and the map's first entrance |
| mission | A map normally available only in Mission mode |

Use `object-276` as the entrance to start two metres from the first
object of that kind on a listed stage. The test adjusts the start
position in memory for objects and save points.

After 240 idle turns the test tries 360 turns of movement and combat,
with a limit of 1,500 turns. It reports the first use of each stage
handler, piece, event, unit type, scene, movie and draw type. The test
device counts accepted draws without rendering. The run stops on
nonfinite transforms or movement and on events that could read past
the end of their action list.

A passing start tells you which code ran. The player still has a new
game's inventory and event flags. A real map transfer uses
`map_switch_run` and can bring pieces of the previous map with it.
A real save restores the player's state and the resident stages.

For a crossing or listed stage, the first entrance can be in another
room. Watch for `whole pattern in no stage` or `no heap address`.
The game can unload the chosen stage before the first event asks for
its files. Check distances from loaded rooms too. Carried items can
start at the origin and a player without a floor can fall until the
game resets their position.

### Sweep several maps

```sh
python3 native/tests/synthetic_starts.py build/source-release/source_disc \
    /path/to/extracted/disc --out build/sweep
```

The sweep runs two processes at a time with two busy polls per read.
It covers default, link, crossing and saved starts on difficulty 1.
Keep the results private.

| Option | Use |
|---|---|
| `--kind`, `--difficulty`, `--map` | Repeat to select several values. |
| `--check` | Require a start on each selected map at each difficulty. |
| `--start 1-4-7-none-0` | Run one named start. |
| `--stopped-in starts.tsv` | Repeat the starts that failed. |
| `--same-as starts.tsv` | Compare results row by row. Add `--subset` to compare a selection. |
| `--drew-on 22 "mirror strips"` | Require a draw on map 22. Use `--drew` for any selected map. |
| `--at-place` | Check that play begins within a metre of the chosen position. |

`starts.tsv` records each run. `ran.tsv` counts starts by handler,
piece and event, including starts where the player occupied the entry
stage. The summary groups failures by cause, lists unvisited stages
and reports retries. The first timeout leaves `.timeout.out` and
`.timeout.err`. Compare like builds. Debug and Release can differ in
the low bits of positions and by one strip on map 20.

`source_synthetic_starts` checks eleven default starts for a stage
handler, a piece, player placement and a draw outside a mirror.
`source_synthetic_places` checks two links, a save and two objects.
An opening can move the player on the first turn, as on maps 4 and 63.
`source_synthetic_lone_map` loads a stage that shares pieces with an
absent map and unloads in the same turn.

Append `scene-65` to request a scene during play. The test checks the
map file, event addresses and room on return, then checks the floor
for 60 turns. `evict-65` loads a third map during the scene. The
`source_synthetic_scene_here` and `source_synthetic_evict_here` tests
use the player's map. Their `_away` variants use another map.
`source_synthetic_evict_away` exposes a restore from the wrong file
after both buffers have lost the player's map.

## Startup and title settings

```sh
source_disc /path/to/extracted/disc --title build/local/menu
```

`source_title` starts with a temporary profile. It checks that an
early Start press has no effect and a new press at the title reaches
the main menu. With Metal it reads back the startup movie, title and
menu. The movie frame must match every pixel in the unscaled 4:3
image. Omit the output directory for a CPU-only run.

### The utility drive

The Xbox installs chapter archives on its hard drive. The Mac port
keeps the directory and any modified blocks in memory. A background
thread in `platform/copied_file.cpp` compares each write to the disc
and discards identical blocks. The next read fetches them from the disc.
Keep the disc mounted throughout the session.

The game copies 64 KB at a time and sleeps for 50 ms between chunks.
In the app, the next chunk can wake the worker early for up to 2 ms
of host time per turn. An empty poll still waits the full interval.
While the Mac waits on I/O, empty polls are at least 100 ms apart to
give a sleeping drive time to spin up.

Tests use the Xbox schedule by default. Set `NGB_TEST_PLAYED_COPY=1`
to use the app schedule. The `source_played_` tests cover chapter
startup, failed reads, a stalled drive and a two-second delay.
`source_archive_pieces` changes a file and removes it during a copy.
It skips if the temporary directory can't hold a clone of the disc.

A failed utility read falls back to the disc. A failed disc read
displays the game's error screen inside the calling task. Play stops
there, but the copy worker has its own stack and must keep running.
`source_failed_read` triggers the error during installation.

### Frame timing

`xbox_main` runs on the simulation thread. Each `D3DDevice_Swap`
returns control to the test or the window for the next input sample.
Ending the session unwinds the game stack and releases the remaining
device resources, even from inside an error screen.

The test device advances one vertical blank per turn at 60 fps and
two at 30 fps. Interlaced movies also take two. A window paces
`device_step` at 1001/60000 of a second per blank. `source_title`
uses a simulated clock to check 30 fps during installation and at the
menu. The movie, music and game should keep their speed.

`ngb_game_cycles` counts cycles from the blanks the game spends in a
frame. A long wait inside the game can make it drop particles, shadows
and sounds. A slow Mac frame alone can't.

### Menus and demos

| Test | What to check |
|---|---|
| `source_options` | Leave Options with B. Image bank 0 must reload at its old address. Open Ranking, select a flag and return. |
| `source_restart` | Hold Start and Back at the menu and again in Chapter 1. Check bank 0 and reenter the menu each time. |
| `app_session_leave` | Exit to the Dashboard or another game. The Mac session ends after the game closes audio and files. |
| `source_attract` | Let every title demo play in order, then press Start in each one. The first press returns to the title and the second opens the menu. |
| `source_attract_start` | Press Start during the first load. The pending read must cancel before the game frees its buffer. |
| `source_attract_pictures` | Compare traces with and without capture and save a frame per demo when Metal is available. |

The game can skip a demo that loads too late. Use
`NGB_TEST_READ_POLLS=2` for the attract tests outside CTest.
The fourth demo must draw both player and stage shadows and change
at least 100 pixels in one frame. In the first demo an empty set of
visible parts can give the shadow projection an infinite scale.
The renderer counts 18 skipped strips under `D3DTS_PROJECTION`.

`platform/network_device.cpp` reports an offline console. A socket
request stops the run.

### Profiles

`source_profile` uses synthetic saves in a temporary SQLite database.
`source_profile_disc` repeats the tests with the disc tables. The tests
remount the database, list slots, save, load by name and overwrite a
slot. Only the eight motion pointers that the game rebuilds may change.
A failed commit must preserve the previous save.

A second session can update a slot while a menu is open. Continue
checks the revision and digest, since two copies of a profile can
reach the same revision with different saves. A stale write refreshes
the list, summaries and permissions together and asks for a new choice.
A failed refresh leaves the old list intact. A failed initial listing
stops the run to avoid treating the profile as empty.

| Problem | Result |
|---|---|
| Damaged row or save name | Replacing it moves the old data to `damaged` in the same transaction. That table has no size limit. |
| Damaged database page | The affected slot can't be overwritten. Other slots remain available. |
| Valid save digest with the wrong length | The save belongs to another layout. It can't be loaded or replaced. |
| Settings with the wrong length | The profile refuses to mount. |
| Lock lasting over half a second | The first settings read stops the run. A later failure blocks writes until a read succeeds. |

The profile checks save order, controls, language and several settings,
plus the difficulty, chapters, player sets and shade preset in a save.
It doesn't validate every index into a disc table. The Mac port also
enlarges the owner and inventory arrays. Card titles at or above 64
can still read event flags as on Xbox.

`source_damaged_settings` starts with zeroed settings and one save.
`source_damaged_order` uses an invalid count of 200 saves. Both require
confirmation before replacing settings and check that the existing
save survives a restart. The app reports [unsaved settings](PLAYING.md#saves)
in the title bar.

## Connected New Game run

```sh
source_disc /path/to/extracted/disc --connected build/local/connected
```

`source_connected` starts with a fresh profile and plays through the
fortress door using controller input. With Metal the optional output
directory receives twelve frames. Use `--connected-window` on a
visible desktop to check presentation of those frames without saving
them. The display can drop intermediate frames.

| Checkpoint | Expected result |
|---|---|
| New Game | The menu selects difficulty and player set. The opening movie plays to the end. |
| Entry scene | The scene snapshot preserves event 486. The event finishes on the next eligible map turn after restore. |
| First encounter | Follow the note, watch the scene above the ledge and clear the Genin. |
| Pole | Grab, swing, release and cross from stage 27 to 28. Both the crossing and the next turn require floor support. |
| Fortress door | Clear event 71, kick off two walls, win the fight and push against the door for 24 turns before pressing X. |
| Inside | In stage 29, event 104 places three opponents from four possible positions. Check the level count after event 106. |

The whole route stays on map 0. At the crossing the game can still
place Ryu in stage 27 while only piece 5 of stage 28 supports him.
`source_support` repeats the sphere query, unloads stage 28 and
rebuilds the active list. The query must now miss. The test ends
after this synthetic unload.

## Short routes

Short routes start at `xbox_main`, press B to skip the startup movie
and use the Japanese console setting to exercise the font and subtitle
loaders. The connected route uses English.

Under Xbox rules, Start skips a scene only after you've seen it.
The first run uses Start and Back to restart and save the viewing
history. CTest passes a copy of that profile to each subsequent run.
Add a final directory argument to capture frames on a Mac with Metal.

| Test | Option | Checkpoint |
|---|---|---|
| `source_entry` | `--watch-entry entry.sqlite` | Watch the opening movie and scene. Keep the profile. |
| `source_entry_skip` | `--skip-entry entry.sqlite` | Skip both. |
| `source_menus` | `--menus entry.sqlite` | Inventory and map |
| `source_trail` | `--watch-trail entry.sqlite trail.sqlite` | Watch the scene above the ledge. Keep the new profile. |
| `source_controls` | `--controls trail.sqlite` | Moves, rumble and reconnection |
| `source_one_press` | `--one-press trail.sqlite` | One X press |
| `source_picture` | `--combo trail.sqlite pictures` | Three X presses and Metal capture |
| `source_support` | `--support trail.sqlite` | Stage crossing and synthetic unload |
| `source_fortress` | `--fortress trail.sqlite` | Fortress door and interior |
| `source_synthetic_difficulty` | `--synthetic-difficulty-0` | First streams on difficulty 0 |
| `source_stage_0` through `source_stage_4` | `--stage 1 entry.sqlite` | First stage at the chosen difficulty |

During the transition to play, `game_modes_run` releases menu buffers
and runs nine file steps. Slot 1 starts the other nine play tasks.
The tests check their first turn, the render surfaces, shadow programs,
palette release and data file. The Japanese path checks both languages,
all two-byte characters and the subtitle bank.

The opening movie uses two reserved buffers. A full viewing produces
2,940 frames, 2,941 draws and 67 new CRI cues. During installation a
held Start must leave the prompt open until release and a fresh press.
The next press waits for the chapter prompt. The tests compare copied
bytes and check the first two turns of unit and contact history.

Difficulty 0 normally follows the offer after three defeats.
`source_synthetic_difficulty` sets it before New Game loads its files.
It checks the neighboring stage and the first ADX track through the
fade, then exercises pause, read failure, retry and looping separately.

`source_stage_1` stops at the chapter prompt to check the event bindings,
player files, collision ranges, room bounds, groups and shaders. It then
isolates the piece, glare, swarm, read cancellation and camera tests.
The glare test varies the wall coverage from zero to half to full.
The other four stage tests override the difficulty and report `SYNTHETIC`.

## Synthetic stages at the chapter prompt

These tests use the `source_entry` profile. They replace the map and
stage requested by `play_begin` before `map_change` reads them. The
game loads the stage and holds play at the chapter prompt. To test the
next stage, the fixture requests Retry and repeats the override.

| Test | Option | Coverage |
|---|---|---|
| `source_synthetic_pieces` | `--synthetic-pieces entry.sqlite` | Start and step handlers for every piece record type across eight stages |
| `source_synthetic_records` | `--synthetic-records entry.sqlite` | Item records, two swarm objects and water on four stages |
| `source_synthetic_events` | `--synthetic-events N entry.sqlite` | A controlled stop before the prompt on each map with an invalid event list |

The piece test forces visibility and a fog signal. Only level points
may change in the file. The record test sets a nonzero item kind in
memory because all examples on disc use zero. It positions the camera
for the swarms. Particle and water counts vary with the random state.
`tests/check_stops.py` checks each event failure for the map, file and
first invalid event under `map_change`.

## On to the first save point

`source_save_point` continues the connected route to the first statue
in stage 32. Ryu clears the yard and ramp, enters the keep in stage 30,
breaks two walls and skirts the trapdoor. The script skips the chests,
uses no items and stops before pressing X at the statue.

```sh
NGB_TEST_READ_POLLS=2 source_disc /path/to/extracted/disc --save-point save-point-pictures
```

The test checks event state, room, stage, control, floor support and
health. With an output directory it captures six more frames. A defeat
ends the run. Try several read seeds after changing the script.

## Save, load and continue

`source_save` runs `tests/check_save.py`. Six processes share a
temporary profile or a copy of it. Each option takes a profile path
and an optional directory for captures.

| Option | Expected result |
|---|---|
| `--save` | Save at the statue and walk away. The saved position is one metre in front of the statue. |
| `--continue` | Load from the menu, cross the broken wall, lose to two soldiers and choose Continue. The save stays intact. |
| `--stale-continue` | Another session replaces the save. Continue fails and the load screen offers the newer revision. |
| `--refused-save` | A second connection holds the file. The game reports the failed overwrite and returns control. |
| `--save-over` | Load the original save and overwrite it at the statue. The row advances one revision. |
| `--continue` | Load the replacement in a fresh process. |

The driver records the world while the save screen holds the map.
It compares player state, inventory, progress, map marks, events and
placements before the first event runs after loading. It checks again
when control returns, allowing for facing, elapsed time and two events
that run on every load. The first stick input must move Ryu immediately.
Defeat and a refused write must leave the saved row byte for byte intact.

At this statue no event flag is set and the initial slot items already
match the save. Use a later save to test restoration of those values.
Two minutes without a screen, mode or archive-sector change ends the
test. Debug capture can exceed that limit while copying the map.

## Play on through the fortress

`tests/fortress_runs.py` starts each route from a copy of the previous
save. CTest supplies the prerequisite saves when you select a later
test. The first route starts with `--save` at the statue.

| Test | Option | Route |
|---|---|---|
| `source_fortress_key` | `--fortress-key` | Fall through the trapdoor, loot the pit, climb the shaft and collect the key from the armor. Save at the statue. |
| `source_fortress_chapter-2` | `--fortress-chapter-2` | Unlock the door, defeat Murai and return to the statue in Chapter 2. |
| `source_fortress_well` | `--fortress-well` | Descend the well from map 0 to map 1 and return. Keep the Chapter 2 save. |
| `source_village_river` | `--village-river` | From the same save, descend the well, cross the cave and swim to the first statue on map 1. |
| `source_village_yard` | `--village-yard` | Get the bow, buy medicine and clear the yard. Defeat the four horsemen and save beyond the gate. |

The script jumps away from Murai's counters and grabs, then closes
in to attack. Against the horsemen it guards, releases the stick to
avoid rolling and strikes as the lancers turn. It uses Ninpo at close
range and fires at archers as they ride away.

The last fight exposed a timing limit. At 25 polls with seed 6 the
script ran out of arrows and the last archer stayed out of reach for
40,000 turns. CTest uses two busy polls for the yard. For the Chapter 2
and well tests it uses up to 60 polls with seed 1 to exercise loading
pauses.

## The well between maps 0 and 1

`source_fortress_well` reaches the well by playing through Chapter 1.
For a faster check, `source_link_synthetic_start` begins from a save
that `source_make_synthetic_starts` prepares in the first room.

`--synthetic-link-start PROFILE` runs event 344 to end Chapter 1,
applies the persistent changes from events 254 and 345 and runs event
54 for lighting. It changes health, money and a level counter to make
a lost value visible, then opens the save screen. The inventory, music,
reverb and most room events still belong to a new game.

`--synthetic-link PROFILE [PICTURES]` loads that save in another process.
From here the controller drives the game. Ryu takes the item beside the
well, steps into the bucket and presses X.

1. While map 1 loads, map 0 stays active. Health, items, money, score,
   progress and difficulty carry over. Play time advances each turn.
   The test checks for a random seed reset and reports how many random
   numbers the transition used.
2. On the turn after loading, every stage and unit must belong to
   map 1. Ryu arrives at the entrance. After 180 turns event 2 releases
   control and the held stick must move him immediately.
3. The well keeps map 0's stage files resident until Ryu leaves it.
   On the trip back, map 0 must recover its fog, lights and event state
   except for the door events.

`tests/check_link.py` checks real, immediate and delayed reads.
`source_link_pictures_synthetic_start` compares traces with zero, one
and three captures per turn on the same slow reads outside Debug.

### Failed transfers

`source_link_fault_synthetic_start` injects one failure or a 12-second
delay. Use `--synthetic-link-fault PROFILE FILE ANSWER` for preloading
during the descent. For a transfer that holds play behind a loading
screen, pair `--synthetic-change-start` with `--synthetic-change-fault`.

`FILE` selects a utility model (`copy`), the map file (`map`), a stage
model (`stage`) or the control run (`nothing`). `ANSWER` takes `error`
or `late`. Unset `NGB_TEST_READ_POLLS` for a 12-second delay. The
four-second timeout would otherwise end the test early.

A utility failure retries from disc. A late read must complete once.
A disc failure must match a successful run up to the error screen,
then leave units, events, stages, random state and the in-memory save
unchanged for 300 frames. A fresh process must load the original save.

### Return trips and defeat

`source_link_return_synthetic_start` makes four round trips. Each
map file loads once into its own buffer. The inactive buffer must stay
intact. Leaving the well on alternate trips releases and reloads stage
files. Trips three and four should reuse the resources of the first two.

`--synthetic-link-defeat PROFILE` loses the first fight on map 1.
Continue must restore the saved map and release both buffers before
another crossing. The test uses a save on each side of the well.
`--synthetic-link-save` opens the save screen early on map 1.
`--synthetic-link-retry PROFILE` loses without a save and must start
a new game on map 0. These tests cover two maps.

## Defeat, Retry and Quit

`source_retry` (`--retry`) puts Ryu in reach of the soldiers on the
first ledge and lets them defeat him. The game holds the last frame
for 180 turns. Each turn takes two vertical blanks and one game step.
The next two frames skip the wait, then normal pacing resumes.

Pressing A at the prompt restarts the map. The test checks the chapter
prompt and first stick input. The game can still read old units after
releasing their model blocks, so the port keeps each model directory
until a write replaces its file. `--models` checks that case with a
movie surface.

`source_quit` (`--quit`) selects the second answer. The game must
release the units, reload shared images and return to the title.
Start must open the main menu with no saved game.

## Entry and in-play scenes

```sh
ctest --test-dir build/source-release -R 'source_(entry_skip|trail|one_press)' -V
```

`source_entry` watches the opening movie and scene. Start has no
effect during the first viewing of the scene. `source_entry_skip`
uses the resulting profile and holds Start through the return to play.
`source_entry_skip_unseen` uses a fresh profile and the Mac app's
first-viewing skip option.

The scene temporarily replaces the world. On return, event 486
finishes on the next map turn. Placement follows a turn later. A held
stick must reach Ryu as soon as event 2 releases control.

`source_menus` adds a weapon and map to the inventory. It checks the
weapon's model after equipping and reloading, rejects a copy for the
wrong character and verifies a changed map mark on the next frame.

`source_trail` follows a recording up the ledge. Event 22 requests
the scene. Start on turn 181 skips it only on replay. Both paths
restore event 23 with work pending. The next map turn starts event 27,
finishes event 518 and queues file release. The shared script stays
resident. The stick registers on the second turn and Ryu moves on
the third.

## First encounter

```sh
ctest --test-dir build/source-release -R 'source_(one_press|picture)' -V
```

Both tests skip the scene above the ledge and take five steps. One
press of X misses. Adding two more presses lands a hit on a Genin.
The observer reads the live program slot after `transition_choose`
returns and before the next choice clears the requests.

| Turn | What happens in the combo |
|---|---|
| 1 | Press X. |
| 13 | Ryu consumes the second X press. |
| 21 | The contact pass registers a strike. |
| 22 | The Genin senses the hit, loses 80 health and returns `MOVE_NONE` with a blow pending. |
| 24 | The reaction starts. |
| 25–26 | The third X press waits in the queue for one turn. |

## Read back a live encounter on Metal

`source_picture` uses the profile from `source_trail`. Run it through
CTest or pass the profile and output directory directly.

```sh
source_disc /path/to/extracted/disc --combo build/source-release/trail.sqlite build/local/combo
```

The test identifies Ryu by his live vertex buffers. It keeps frames
from turns 1, 21 and 26 until turn 36, then renders each twice, with
and without Ryu. At least one RGB pixel in each pair must change.
The PNGs show the full frame. A second check scales the projection
for a 960 × 640 window.

Without Metal, `source_picture` skips and `source_fortress` still
plays the combo. `frame_lifetime`, `raster_device` and `vertex_program`
use synthetic data and need no disc.

### Capturing a draw

At each indexed draw, `SourceFrame` reads the camera, model matrices,
blend weights, vertex streams and XPR textures. It resolves sprites
and palettes against loaded image banks. Clear color, depth bias, fog
and vertex colors come from the state the game set for that draw.

`platform/vertex_light.cpp` applies lighting and materials. Highlights
come after texturing and before fog. `platform/kept_inputs.cpp` tracks
the last value of each vertex input across draws, including draws
outside a capture. A vertex with no normal inherits the previous one.
If the first draw needs a normal before the game sets one, the port
skips the draw and logs it.

A texture stage can derive coordinates from camera-space position,
normal or reflection. Each stage selects a mip level using its own
filter and bias. At a grazing angle the original-look renderer uses
the direction of greatest compression. The app also supports
[anisotropic filtering](#render-quality).

Unsupported states such as spotlights, two-sided lighting and cube
textures stop capture. For draws it can skip, the port logs the state
and draw count. It also reports visible triangles with depth bias
inside twice the near distance, where Metal has finer depth steps.

### Lens flares

The game draws an invisible mesh for each light before the scene and
again after opaque geometry. The ratio of passing samples controls the
flare. Metal counts at 720 × 480 even in a high-resolution window and
returns the counts five turns later. The window keeps at most four
frames in flight.

The first count also controls whether the game draws a random number.
To keep replay timing consistent the port always gives it a nonzero
first count, even off screen. Without GPU feedback both counts describe
an unobstructed light. `raster_device` tests partial occlusion behind
a wall.

### Shadow maps

The game renders depth from the light's point of view, then draws
receiving surfaces again. `platform/vertex_program.cpp` interprets
the Xbox vertex programs on the CPU. Metal compares the receiver's
depth with four nearby texels. The white border outside the map
counts as fully lit.

`tests/check_pictures.py` accepts a `RECEIVER_CONSTANT_TEXELS`
omission only on a turn that also reports an empty shadow projection
under `D3DTS_PROJECTION`.

Each shadow pass needs a full clear. A clear without a caster is
valid. Partial clears, alpha tests and stencil tests in the caster
pass stop capture. An unknown vertex instruction skips the affected
strips. Unsupported receiver comparisons, borders and filters stop
capture.

The game can reuse a stage shadow map across turns. Until the first
pass, Metal uses the uniform depth in the model file. Capture stops
if the file contains several depths or a missed frame could have
changed the texture. Capture consecutive frames to preserve that state.

The connected route and title demos write shadow maps beside the
frames, for example `turn-1-focus.png` and `demo-134-casters.png`.
Brighter pixels are closer to the light. `tests/shadow_fill.cpp`
rasterizes the same triangles on the CPU. It allows either result
within 1/64 of a texel of an edge and a depth tolerance based on
the slope over 1/32 of a texel. Subpixel triangles can need more.
The test reports texels with a tolerance above 1/256 of the depth range.

### Copies of the screen

The renderer copies the screen at the draw that requests it. Glow,
sword trails, motion blur, underwater blur and the held defeat frame
can reuse an earlier copy. A single frame rendered in isolation can
therefore lose a trail. For a thrown star, each strip reads the small
texture as the preceding strip left it.

| Effect | How the game uses the copy |
|---|---|
| Water (`src/render/reflector.cpp`) | Displace coordinates with a slope map and apply fog per vertex. |
| Ripples (`src/render/distortion.cpp`) | Blend through a mask or vertex alpha. The game generates some slope maps at startup. |
| Shock waves (`src/screen/ripple.cpp`) | Use the blue vertex component as alpha. |
| Hidden units (`src/render/skinned_shader.cpp`) | Bend the view with skinned normals and divide projected coordinates per pixel. |
| Cave heat (`src/stage/set/cave.cpp`) | Displace the screen with noise, then draw the result on camera-facing patches. The last row and column retain the stage texture. |

Of 26 reflector surfaces in the executable, 19 use the copy alone.
Seven also use mirrors on maps 20, 22 and 23. The pyramid on map 25
has a separate upright mirror.

For a mirror the game renders from a reflected camera into a stage
texture with its own depth buffer. `SourceFrame` collects those draws
as a separate frame. `ScreenTextures` keeps the result until the file
unloads. After a gap in capture the surface waits for a fresh pass.
The renderer skips the unused mirror stencil and adds black when the
game disables a reflection underwater.

### Renderer log

| Log entry | Reason for skipping a draw |
|---|---|
| `image of a mirror` | No captured reflection yet |
| `clear of part of a mirror` | The clear missed part of the texture or used a nearer depth. |
| `copy of the screen in a mirror` | A reflection samples the screen copy. |
| `pixel shader beside a vertex program` | Unsupported shader combination |
| `shader over a copy of the screen` | A shader writes into a screen copy or reflection. |
| `fog of a vertex program` | Varying fog distance or unsupported mirror fog |
| `format of a map of slopes` | Slope format other than V8U8 or L6V5U5 |
| `filter over slopes without a sign` | Filtering before sign conversion |
| `projected coordinates of a program` | Per-pixel division under a slope map |
| `image of the screen in the world` | Missing screen copy |
| `image that no file has` | No recorded write to a runtime texture |
| `pixel shader` | Fixed-function vertices with a pixel shader other than the shock wave |
| `a number that no picture can have` | Nonfinite input or a screen vertex behind the eye |

### Pixel and vertex tests

`source_screen_pixels` and `source_strip_vertices` use synthetic
geometry. They stop at the initial black frame in `graphics_start`,
before any file request. Both belong to the disc build. Only the
pixel test needs Metal.

The SDK offsets pixel centers by half a pixel. The movie, sprite and
projected rectangle tests catch blurring or a one-pixel shift. The
filters use a different offset. Sprites snap to sixteenths of a pixel.
World geometry retains the full fraction, so corners can differ by
1/32 of a pixel. A square must stay square at both aspect ratios.

The pixel test also checks clear color, depth bias, fog curves, texture
coordinates and filters on all four stages, screen copies and shadow
passes. It omits rows at uncertain mip boundaries. The caster test
allows four steps in the 24-bit depth buffer. Near half illumination
either shadow result can pass because filter weights have eight bits.

The vertex test compares the indexed span, diffuse and specular light,
skinning and inherited normals before rasterization. These are checks
against calculated values. Direct Xbox comparisons are still open for
sampling, depth rounding, water fog, reflections and screen feedback.

## The app and its window

`app/main.mm` locates the disc, opens the window and calls
`play_session` in `app/session.cpp`. AppKit runs on the main thread.
The simulation thread submits frames to a serial Metal queue.
Redrawing an exposed window doesn't advance the game.

The disc test program can run the same session with your usual saves.
Add `--from-fight` to use a temporary profile instead. The window
stays blank while a recording plays up to the first fight, then you
take control. This test always uses the original 4:3 image. The app
has no `--from-fight` option.

```sh
build/source-release/source_disc "$HOME/Games/NGB/disc" --window
```

### Presentation

From a visible desktop, run these checks outside CTest. Each waits
for Metal to confirm presentation of specific frames. The first stops
at the main menu. The second uses the profile from `source_trail` and
continues to the first encounter.

```sh
source_disc /path/to/extracted/disc --window-check
source_disc /path/to/extracted/disc --play-window-check build/source-release/trail.sqlite
```

`--window-smoke` runs the title inputs without real-time pacing.
`source_smoke` builds the same frames without a window. `source_window`
uses a hidden window, requests 30 fps after 120 frames and closes
after 60 more. Elapsed time must cover every vertical blank the game
requested. A slow frame makes the game run late.

### Widescreen

The app sets the Xbox widescreen option unless you pass `--4:3` or
`--original-look`. Most tests use 4:3. `app_session_wide` checks the
widescreen session. Match the aspect ratio when comparing runs.
A wider camera can bring more water jets into view and change how many
random numbers the game draws before a fight.

The Xbox back buffer stays at 720 × 480 in both modes. In widescreen
the game widens the camera and chooses the wide movie. The port uses
`platform/kept_shape.h` to preserve the proportions of text and sprites
at each screen edge. `check_round_mark` checks the life bar and a line
of text. Some item art stays slightly wide because the game scales it
by 0.8 instead of 0.75. Full-width frames, the shop list, option rows
and the bonus game menu still stretch.

### Controllers

`pads`, `controllers` and `source_controls` simulate input, vibration
and disconnects. For a hardware check, use two different controllers
in a `--window` session.

1. Try every button and both sticks. Attack with Y and check that
   rumble starts and stops on its own.
2. Hold a trigger and disconnect. Wait for the pause menu. Reconnect
   and press A. Only the second press should select an item.
3. Disconnect again and take over with another controller. Repeat
   with the keyboard. The first press should leave the menu open.
4. Hold X while switching apps. Ryu should wait for a fresh press
   after you return. Repeat with a release and press in the other app.
5. During rumble, try opening the menu, switching apps and closing
   the window. Each should stop the motors.

### Session tests

`session_watch` in `app/watch.h` exposes the session to tests.
`ngb_app_parts` checks that the app links no test objects and reads
no test settings or environment variables.

| Test | Coverage |
|---|---|
| `app_folder` | Invalid disc paths and launch options |
| `app_session` | Missing or empty archives and movies, then 300 turns with a private profile. Pass a longer duration for memory readings every 1,000 turns. |
| `app_session_flash_step`, `app_session_saved_flash_step` | Launch with a one-time override or a saved preference, then reopen the profile to check what persisted. |
| `app_session_stop` | Dialog text after an assertion or memory fault |
| `stop_notice` | Missing, blocked or unread standard error |
| `app_session_unsaved` | A conflicting settings write from another session |
| `source_window_from_fight` | The first 60 turns after the recording |
| `source_image_reuse` | Replacing a palette, texels or format at a reused address while older frames retain their images |

The tests inspect the dialog text without opening the app's dialogs.

### Render quality

A `Frame` describes the game's 720 × 480 back buffer.
`RenderQuality` in `metal/quality.h` defaults to the original look.
The app uses `sharp_quality()` unless you pass `--original-look`.

| Feature | App default |
|---|---|
| Resolution | Follow the window between 1080 and 2160 lines. Average covered pixels for smaller windows. |
| Screen copies | Scale full-size copies with the window. Keep glow, trails, heat and shadows at their original sizes. |
| Edges | Four samples per pixel through the last depth draw. The original look filters the finished scene. |
| Menus | Preserve the original pixel coverage of each sprite to prevent gaps and color bleeding. |
| Texture filtering | Use 8× anisotropy on world geometry and interpolate between levels for enlarged textures. |
| Texture detail | Generate a level at twice the original size on the GPU, up to 32 textures per frame. Wait eight frames after a write. If the GPU reports an error enlarging a texture, log it and keep the original. |
| Heat | Interpolate slope samples to avoid visible blocks at high resolution. |
| Lens flares | Replay depth at 720 × 480 with the original filters so resolution changes don't affect visibility counts. |

`Pace` lowers the pixel count to about 72% if six frames in a second
exceed 14.5 ms of GPU time. It can step down once per half second.
It tries a higher resolution after ten good seconds, or two if fewer
pixels didn't help. An early reversal doubles the next wait.

On a busy M2 Pro the first fight took a median 10.5 ms per frame at
3024 × 1701 and 8 ms at 2560 × 1440. At the opening waterfall a third
of frames at the higher resolution exceeded 16.7 ms. Use
`raster_device`, `fine_textures` and `picture_quality` to check
filtering, sizes and pacing.

### Reproduce a failure with app_hunt

Build `app_hunt` explicitly and give it a disposable copy of a profile.
It draws frames and mixes sound off screen. It records controller
input in `FILE.pad`, which you can replay as a script.

```sh
cmake --build build/source-release --target app_hunt
build/source-release/app_hunt DISC saves=FILE seed=7 turns=20000
build/source-release/app_hunt DISC saves=FILE script=steps.txt after=1 seed=7 turns=20000
```

Write one instruction per line. `2 A` holds A for two turns and
`30 -` waits 30 turns. `tap A until play 9000` waits up to 9,000
turns for control. `control 50 l0,28544` holds the stick for 50
controllable turns. `random 600` supplies random input. `after=1`
continues random input after the script.

| Options | Use |
|---|---|
| `menus=40`, `polls=60`, `unplug=1` | Open menus more often, delay reads or simulate a disconnect. |
| `flash=40` | Enable Flash Step and use it for 40% of choices outside menus. |
| `items=1`, `start=CHAPTER-MAP-STAGE` | Give every item or set a synthetic start. Script commands `request KIND VALUE`, `whole FLAG`, `end KIND` and `mode MODE` also override game state. |
| `pictures=0`, `wide=0` | Disable capture or use 4:3. Compare traces with `NGB_TEST_TRACE`. |
| `shots=DIR`, `sparse=1 every=0` | Save captures or restrict them to `shot NAME` commands. |
| `looks=original,sharp,a8s2` | Compare renderers. `a8s2` uses 8× anisotropy and two samples. `a8s2f` adds fine textures. `steady` uses the app's adaptive resolution. |
| `width=3024 height=1964`, `times=1` | Set display size and write GPU timings to `FILE.LOOK.times`. |
| `at=5600-5620,5700`, `part=X,Y,WIDTH,HEIGHT` | Capture selected turns or a rectangle. `draw=5000` skips rendering until turn 5,000. |

The report counts visits, flags blank frames and identifies turns
longer than 40 seconds. Keep profiles, scripts and captures private.

## Flash Step

[Flash Step](PLAYING.md#flash-step) is an optional move in the Mac
port. You can turn it on under **Options → General Settings**.
The game saves your choice in the profile’s `mac_options` table when
you leave Options. The `--flash-step` flag enables it for one launch.
`mac/pads.h` defines the button layout and `platform/flash_step_hooks.h`
connects the move to the game.

### Timing

The game takes 60 steps per second. With the defaults in
`flash_step/numbers.h`, Ryu disappears for 12 steps.

| Step | Action |
|---|---|
| 0 | Choose a target and camera path. Start the departure effect. |
| 11 | Check the landing again and place Ryu while he's still hidden. |
| 12 | Show Ryu and start the most recent attack, jump or throw pressed during the move. |
| 13 | Flash Step protection ends. A sword charge is vulnerable as soon as Ryu reappears. |
| 17 | Resume movement from a stick held since departure. |
| 20 | Allow another Flash Step. |

Ryu can cancel an attack, throw, landing or guard. He can't leave
while taking a hit, held, down, climbing, swimming, casting Ninpo or
in a scene. A press waits up to 20 steps on the ground or 10 in the
air. A newer press replaces it, including its aim. A menu, scene or
map change clears the queue.

A sword charge pauses during the step. Essence already on its way
can still raise the charge. Ryu's sparks move with him. Hold K (Y on
a controller) to resume charging or release it while he's gone to
strike on return.

Ryu gets one Flash Step per jump. He has to touch the ground before
another press counts. A blocked step leaves the jump running.

### Targeting and landing

The search tries up to three enemies within 5.5 metres. On the ground
it tries the back, sides and front of each enemy in that order.

From a jump, Ryu lands on his feet unless his target is also in the
air, within 85 centimetres of his height. In that case the search
checks for room behind the enemy and a clear fall to the floor.
Ryu resumes his jump facing the enemy. If he canceled an attack or
throw, he falls instead.

Without a target, the search tries up to 3.5 metres along the stick
direction. It can adjust by 15° to catch the edge of a platform.
If a wall blocks the step, Ryu stays visible and gets no protection.
The search prefers a walkable path unless a jump gains enough
distance or reaches a ledge. A jump can climb 2.3 metres, drop 5.5
metres or cross a five-metre gap.

The whole path needs room for Ryu. It must stay on the same stage and
avoid walls, deep water, exits and event triggers. Ryu can cross
shallow water if he can stand within 35 centimetres of the surface.
The world keeps moving while he's gone, so the second check can
move the landing nearby or return him to the start.

During a backflip off a wall, Ryu still faces the wall. Flash Step
ignores the stick and enemies and checks only the floor directly
below him. If the drop exceeds 5.5 metres or the way down is blocked,
he continues the flip.

The camera tries to keep Ryu in the same part of the frame. It can
turn up to 90° or move closer to avoid a wall. When every camera path
is blocked on a steep drop, the camera can tilt down from its current
position. It resets behind Ryu if it loses sight of him. With a fixed
camera Ryu can land only inside the view.

### Sound and ink

`flash_step/cues.cpp` synthesizes a snap and whistle at startup.
The sound follows Ryu from departure to arrival. At three steps a
second, repeats play 4 dB quieter. After 45 frames the next step
plays at full volume. Menus pause the sound. Movies and loads stop it.
`flash_step/strokes.cpp` shapes the ink around Ryu's joints. The
mesh uses the scene depth buffer so nearby objects can hide it.

### Try a change

Edit `flash_step/numbers.h`, then play from the first fight with
a temporary profile.

```sh
cmake --build build/source-release --target source_disc
build/source-release/source_disc "$HOME/Games/NGB/disc" --window --from-fight --flash-step
```

| Setting | Controls |
|---|---|
| `shown_at`, `leaves_again_at` | Time out of view and earliest repeat |
| `waits_on_ground`, `waits_aloft` | Input buffer |
| `foe_across`, `foe_height` | Target range |
| `most_ahead`, `slide_turns`, `wide_turns` | Untargeted distance and angles |
| `ground_below_most` | Drop from a jump to a walkable floor |
| `ledge_catch`, `drop_most`, `jump_across` | Reachable ledges, drops and gaps |
| `jump_cost`, `passed_cost` | Preference for a walk or a jump |
| `shot_turns`, `shot_shares` | Camera angles and distance |
| `cue_decibels`, `repeat_cut`, `cue_recovery` | Sound level, reduction on repeats and time to recover |
| `ink_strength`, `departure_lives`, `arrival_lives` | Ink intensity and duration |

To try a different duration, configure with `-DNGB_FLASH_SHOWN_AT=10`,
`14` or `18`. The effects follow the new timing. Compile-time checks
reject timings that cut off the ink.

### Tests

```sh
cmake --build build/source-release
ctest --test-dir build/source-release -R flash_step --output-on-failure
```

The first four tests below run without a disc.

| Test | Coverage |
|---|---|
| `flash_step_way` | Landing on synthetic terrain |
| `flash_step_cues` | Generated samples |
| `flash_step_voice` | Timing, stereo position and volume on repeats |
| `flash_step_strokes` | Ink geometry |
| `flash_step_start` | Step out of the shallows and up the first two ledges in Chapter 1. |
| `flash_step_wall_*` | Repeated presses against a wall and two wall flips with no camera cut |
| `flash_step_fight`, `flash_step_air` | Ground and aerial moves in the first fight |
| `flash_step_charge` | Keep the charge and its sparks through the step, then hit the target on release. |
| `flash_step_jump` | Land from the rise, peak and descent of a jump. |
| `flash_step_camera`, `flash_step_ink` | Camera path, framing and ink during combat |
| `flash_step_search_0` through `_8` | Landing search and jump reach on nine maps |
| `flash_step_unused` | Enabling the option without using it leaves turns and audio unchanged. |
| `flash_step_sound`, `flash_step_pictures` | Sound and capture preserve gameplay timing. |
| `flash_step_options` | Toggle Flash Step, restore defaults and leave General Settings by controller. |
| `app_session_flash_step`, `app_session_saved_flash_step` | One-time launch flag and saved preference |

The opening test uses controller input and switches Flash Step off
and back on mid-route. The charge and jump tests use controller input alone.
The fight tests also reset health and position and simulate airborne
opponents, lost targets, hits, blocked landings, interrupted moves,
camera changes and loading pauses.
`source_scene` checks event regions. `source_disc` checks the spacing
of exits and triggers on every map. Sampling can still miss less than
five centimetres of a corner.

For a frame sequence or a silent 720p60 comparison video, use the
profile from `source_trail`. Choose a new video filename. The video
combines nine combat cases with synthetic ledges, gaps and drops.
The `--flash-step-charge` and `--flash-step-jump` tests also accept
a video path as the last argument. Keep the captures private.

```sh
NGB_TEST_READ_POLLS=2 build/source-release/source_disc "$HOME/Games/NGB/disc" \
    --flash-step-ink build/source-release/trail.sqlite build/ink
NGB_TEST_READ_POLLS=2 build/source-release/source_disc "$HOME/Games/NGB/disc" \
    --flash-step-video build/source-release/trail.sqlite build/step.mp4
```
