# Playing on a Mac

[Build the app](../README.md#play-on-a-mac) from your North American Xbox disc, then open `build/source-release/NGB.app` in Finder.

## Keys and controllers

Connect an Xbox controller over Bluetooth or USB, or press **Return** to start on the keyboard. The game shows the original Xbox buttons even when you’re using a keyboard.

| Xbox | Keyboard | Mac controller |
|---|---|---|
| Left stick (move) | W, A, S, D | Left stick |
| Right stick (camera) | Arrow keys | Right stick |
| A (jump, confirm) | Space | A |
| X (slash, interact) | J | X |
| Y (heavy attack, hold to charge) | K | Y |
| B (projectile, cancel) | L or Escape | B |
| Left trigger (block) | Q | Left trigger |
| Right trigger (center camera) | E | Right trigger |
| D-pad (up, left, down, right) | T, F, G, H | D-pad |
| White | C | Left shoulder |
| Black | Z | Right shoulder |
| Start | Return | Menu |
| Back | Tab | Options |
| Left stick click | U | Left stick click |
| Right stick click | O | Right stick click |

These are the default controls. The keys follow the physical layout of a US keyboard.

Press **Start** to skip a movie or a skippable cutscene, even the first time you see it. Hold **Start + Back** for half a second to restart the game. On the keyboard that’s **Return + Tab**. You’ll lose progress since your last save.

The app accepts the keyboard and one controller at a time. Use a controller that macOS recognizes as an extended gamepad. The first one you use stays active until you disconnect it. Rumble follows the game’s settings on supported controllers.

If the controller disconnects, the game pauses when it can. Reconnect it or press a button on another controller or the keyboard to take over. The first press after a disconnect won’t trigger a move.

The game keeps running when you switch apps. Input and rumble stop until you return. Release any held buttons and center the sticks before using them again.

## Saves

Press **X** on the controller or **J** on the keyboard at a save statue. Closing the window won’t save your progress.

The game saves your settings when you leave **Options**. They apply to every save slot. Quit the app before backing up your profile.

```text
~/Library/Application Support/NGB/profile.sqlite
```

If another copy of the game changes the slot you picked, the save screen refreshes. Choose a slot and confirm again.

A warning in the title bar means some settings or unlocks haven’t been saved. If you quit with changes still unsaved, the app tells you why. This warning doesn’t affect saved games.

## Options

Quit the game before changing launch options. Run these commands from the repository root.

### Display

The port starts in widescreen with antialiasing and higher-resolution textures. Metal adjusts the rendering resolution between 1080 and 2160 lines to keep up with the game.

Widescreen shows more of the world on both sides. Some menus and artwork, including the shop sign, stretch to fit. To play in 4:3 at high resolution, launch the app with `--4:3`.

```sh
open build/source-release/NGB.app --args --4:3
```

For the original 720 × 480 image displayed in 4:3, replace `--4:3` with `--original-look`. This changes only the display. First-viewing skips, the stereo mix and the install screen work the same way in both modes.

Changing the aspect ratio can even affect a fight. The game uses random numbers for water jets when they’re in view. A wider view can bring more jets on screen and change which random numbers the enemies get next.

### Flash Step

From the main menu, open **Options → General Settings**. Highlight **Flash Step** and press left or right to turn it on or off. Leaving Options saves your choice for all save slots. A blue 閃 appears beside your health bar and lights up when you step.

To try it for one session without changing your preference, launch NGB with `--flash-step`.

```sh
open build/source-release/NGB.app --args --flash-step
```

Press **Left Shift** or the **right shoulder button** to disappear for a fifth of a second and reappear behind a nearby enemy. Press an attack button while Ryu is gone and he’ll strike as he reappears.

Aim with the left stick or **WASD** to pick a target. If there’s no room behind an enemy, Ryu looks for an opening beside them. With no target, he follows your aim or steps straight ahead. He can cross a gap, climb onto a ledge or drop to a lower floor.

You can chain three steps a second on the ground. In a jump, you get one. Ryu lands on his feet unless he catches an enemy in the air at his height. Then he appears behind them, ready for an aerial attack.

During a backflip off a wall, Flash Step takes Ryu straight down. If there’s nowhere to land, he finishes the flip. On the ground, a blocked step leaves him in place.

You can take a sword charge through a Flash Step. Hold **Y** on the controller or **K** on the keyboard to keep charging behind your target. Release it during the step to strike as you reappear. If you keep charging, you can take a hit as soon as you’re back.

With Flash Step enabled, the left shoulder button becomes Black and clicking the left stick also presses White. **Z** and **C** keep their usual assignments.

## The disc

Keep the extracted files together, with `default.xbe` at the top level. The app reads them while you play. The build instructions use `~/Games/NGB/disc`. If you already have an extracted copy, skip the extraction step and set `NGB_DISC_ROOT` to its full path. Keep it outside `build/`, which `make clean` deletes.

The Xbox copies chapter files to its hard drive. The Mac reads the files in place, so you’ll see the install screen each time you start the game.

If you move the folder, quit the app and give it the new path when you launch it.

```sh
open build/source-release/NGB.app --args "/path/to/extracted/disc"
```

## The build

Install the Xcode command line tools with `xcode-select --install`. The first build downloads Visual C++ 7.1 (32 MB) for its headers. Warnings from the original game code are expected.

After updating the source, rebuild the app from the repository root.

```sh
cmake --build build/source-release --target ngb_app
```

The build reads tables from `default.xbe` and makes the app icon from the title logo in `demo.afs`.

Do not redistribute NGB.app. It contains copyrighted game data and artwork from your disc.

## Alpha testing

Hands-on testing with sound and video covers the opening of Chapter 1 on Apple silicon. The longer runs use scripted input. Controller tests use simulated devices. We’d welcome reports from players using a physical controller, especially after a disconnect.

The stereo mix omits the low-frequency effects channel in movies and positional sounds. We haven’t compared the sound or graphics directly with an Xbox.

## When it stops

If you see **NGB stopped because of an error**, [open an issue](https://github.com/reshaped/ninja-gaiden-black/issues) with the error message and what you did just before it appeared. Your last save is intact.

To copy the error text, launch the game from Terminal and repeat the steps that triggered it.

```sh
build/source-release/NGB.app/Contents/MacOS/NGB
```

The report appears at the end of the output. Remove any personal paths before posting the message. The log also lists graphics effects the renderer skipped or approximated. Please keep full logs, screenshots, recordings, saves and disc files private.

If the game tries to open the Xbox Dashboard, the app displays a message and quits. Reopen it to continue from your last save.
