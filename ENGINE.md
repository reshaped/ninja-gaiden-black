# Xbox game engine

The Xbox game lives in `src/` and its libraries in `sdk/`. The Mac port compiles that code for Apple silicon. The window, input and audio devices, storage and Metal renderer live in `native/`.

## One frame

At 60 fps the game takes one step per frame. At 30 fps it takes two. Either way, it reads the controller 60 times a second.

1. [`frame_loop`](src/system/main.cpp) polls the controllers and calls `tasks_run`. The scheduler polls again before the second step.
2. During play, the [map’s tasks](src/map/task.cpp) read the input, move the characters, advance animations, check for hits and position the camera.
3. [`frame_task_queue`](src/render/frame_task.cpp) queues the scene on the last step. Back in `frame_loop`, the game updates the sound channels and swaps buffers.

The [scheduler](src/system/task.cpp) visits each task slot in order. The map runs in slot 1 and cutscenes run in slot 2. A cutscene can begin on the same step the map requests it. The map can’t see the end of the cutscene until the next step.

Each task has its own stack. In [`partition_open_wait`](src/file/partition_wait.cpp), a task requests an archive once and calls `task_leave(1)` while it loads. On the next step the task picks up inside the loop and checks whether the archive is ready.

## How enemies choose a move

Each enemy has a virtual controller. [`decision_update`](src/ai/decision.cpp) clears it before running the enemy’s script. The script can aim the stick, press a button or hold one down.

Ryu and his enemies use the same [transition code](src/character/transition.cpp) to choose moves. Each character’s data file contains short programs that test the controls, equipment and surroundings. `transition_choose` runs the programs in order until one selects a move.

When a move requires a button hold, [`current_held`](src/character/input.cpp) checks how long you’ve held the button. An enemy passes the same test by holding the button for just the current step.

## Metal on the Mac

The [Mac app](native/app/session.cpp) starts the game at `xbox_main`. The game still issues Direct3D draw calls. [`SourceFrame`](native/platform/source_frame.h) collects the geometry and render state for each call.

When the game swaps buffers, control returns to the app. The [Metal renderer](native/metal/renderer.h) can then draw the frame at the window’s resolution.
