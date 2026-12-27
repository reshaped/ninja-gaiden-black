"""Verify who supplies the game's code to a target, and how it was compiled.

config/symbols.txt names every function and datum of the game, and
config/splits.txt the source of each. The Xbox build proves both against the
retail program, so they owe nothing to the target that is checked here.
"""

from bisect import bisect
from collections import Counter
from pathlib import Path
import re
import subprocess
import sys

from check_entry import check_entries
from compile_lines import check_compiles

repo = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(repo / "tools"))
import config

# The port's devices, and what a game that is played must reach in them.
DEVICES = {
    "native/platform/fiber.cpp": "SwitchToFiber",
    "native/platform/archive_device.cpp": "ADXF_OpenAfs ADXF_ReadNw ADXF_ReadSj32 ADXF_GetStat",
    "native/platform/pack_bindings.cpp": "ngb::bind_map ngb::bind_scene",
    "native/platform/profile.cpp": "ngb::read_settings ngb::write_settings ngb::read_game ngb::write_game",
    "native/app/utility_drive.cpp": "CreateThread ReadFile WriteFile",
    "native/app/session.cpp": "play_session XInputGetState",
    "native/app/draws.cpp": "D3DDevice_DrawIndexedVertices D3DDevice_DrawVertices D3DDevice_DrawVerticesUP "
                            "D3DDevice_RunPushBuffer",
    "native/app/picture.cpp": "picture_start picture_end",
    "native/platform/source_frame.cpp": "ngb::SourceFrame::strip",
    "native/platform/display_device.cpp": "D3DDevice_Swap Direct3D_CreateDevice",
    "native/platform/sound_device.cpp": "IDirectSoundBuffer_Play",
    "native/platform/stream_device.cpp": "ADXM_SetupThrd",
    "native/platform/movie_device.cpp": "mwPlyStartFname",
    "native/metal/renderer.mm": "ngb::Renderer::submit",
    "native/mac/audio.mm": "ngb::mac::Audio::Audio",
}
# These and the devices may supply names of the Xbox's libraries. Nothing else
# of the port may, and the game's own names come from src/ alone.
ADAPTERS = {*DEVICES, *(f"native/{name}" for name in (
    "app/console.cpp app/file_cache.cpp app/render_states.cpp app/save_devices.cpp platform/device_traps.S "
    "platform/game_clock.cpp platform/graphics_memory.cpp platform/network_device.cpp platform/push_commands.cpp "
    "platform/stream_buffer.cpp platform/texture.cpp").split())}
# But for the array of units and two tables, which sources for the Xbox's
# assembler hold. The last is a library's, folded into a function of the game.
OWN = {"native/platform/units.cpp": "units",
       "native/platform/device_traps.S": "hori_dial_help hori_dial_points mwrna_finish_hook"}
# A test without a disc brings the few pads, reads and devices that it needs.
# source_disc and the app may have none of these.
STAND_INS = {
    "native/tests/source_task.cpp": "frame_steps gamepads_poll gamepads_send_rumble pads_update "
                                    "partition_set_path partitions partitions_load_status",
    "native/tests/source_scene_request.cpp": "frame_steps gamepads_poll gamepads_send_rumble pads_update scene_task",
    "native/tests/source_scene.cpp": "texture_level_describe",
    "native/tests/source_profile.cpp": "CreateThread GetTickCount D3DDevice_SetGammaRamp",
    "native/tests/scene_read.cpp": "ADXF_OpenAfs ADXF_ReadNw ADXF_GetStat ADXF_GetFsizeSct ADXF_Close",
    "native/tests/scene_fog.cpp": "D3D__RenderState D3D__DirtyFlags D3DDIRTYFROMRENDERSTATE "
                                  "D3DDevice_SetRenderState_FogColor",
    "native/tests/arithmetic.cpp": "reciprocal_sqrt",
}

# Where another supplier would make a run worthless. A target must reach each of
# these in the source that has it in the game, or in the device above.
TASKS = "tasks_run task_start SwitchToFiber "
SCENE = TASKS + "scene_play scene_is_playing "
SAVES = ("save_write save_read save_game_write save_game_read save_list_read_thread saved_game_load system_save_load "
         + DEVICES["native/platform/profile.cpp"] + " ")
WORLD = SCENE + ("map_play_step stage_build scene_task scene_start scene_commands_run play_task "
                 "events_load events_run event_actions_run load_queue_task read_queue_task archive_file_read_start "
                 "ngb::bind_map ngb::bind_scene ")
REACHED = {
    "source_task": TASKS + "tasks_hold tasks_release partition_open_wait",
    "source_scene_request": SCENE,
    "source_scene": WORLD,
    "source_profile": SAVES,
}
PLAYED = WORLD + SAVES + " ".join(DEVICES.values()) + """
    xbox_main game_start frame_loop startup_run game_systems_init game_boot game_main_loop play_begin
    map_task map_stages_start directory_load gamepads_poll
    units_step_task current_action_step transition_choose current_blow_resolve contact_task
    frame_task draw_task graphics_start frame_present vertex_strip_draw D3DDevice_SetTransform
    sound_device_start channels_update track_play_fading_in movie_play"""

build = Path(sys.argv[1])
target = sys.argv[2] if len(sys.argv) == 3 else 'source_task'
# The app and the disc's tests link one session.
plays = target in ("source_disc", "ngb_app")
if not plays and target not in REACHED:
    raise SystemExit(f"Unknown fixture: {target}")
graph = subprocess.check_output(
    ["ninja", "-C", build, "-t", "graph", target], text=True)
commands = subprocess.check_output(
    ["ninja", "-C", build, "-t", "commands", target], text=True)
for line in (graph + commands).splitlines():
    if re.search(r"ngb_(game|contacts|devices)|native/(game|host)/|\bNGB_HOST\b|-DNGB_HOST", line):
        raise SystemExit(f"Comparison dependency in {target}: {line}")
if plays and re.search(r"fixture_world|/fixture/(src|sdk)|/scene_request[.]dir", graph + commands):
    raise SystemExit("Fixture data in the source disc target")
compiled = check_compiles(commands, repo)
if target == "ngb_app" and (tests := [source for source in compiled.values() if source.startswith("native/tests/")]):
    raise SystemExit(f"The app has objects of tests: {tests}")

# The source of each name of the game. The port calls the game's main xbox_main.
ranges = sorted((part.start, part.end, source)
                for source, parts in config.splits(repo / "config/splits.txt").items() for part in parts)
sources = {}
for symbol in config.symbols(repo / "config/symbols.txt"):
    start, end, source = ranges[max(bisect(ranges, (symbol.address + 1,)) - 1, 0)]
    name = "xbox_main" if symbol.name == "main" else symbol.name
    sources[name] = source if start <= symbol.address < end else ""

# Every external name that the target's objects define, linked or not. The
# linker says nothing of a second one that it leaves in an archive.
listing = subprocess.check_output(["nm", "-m", "-A", *compiled], cwd=build, text=True)
defined = re.findall(r"^(.+?\.o): [0-9a-f]+ (?:\([^)]*\) )+(weak )?(?:private )?external (?:automatically hidden )?(?:\[[^]]*\] )*(\S+)$",
                     listing, re.M)
symbols = sorted({symbol for _, _, symbol in defined})
plain = subprocess.run(["c++filt"], input="\n".join(symbols), capture_output=True, text=True, check=True).stdout
# Without the arguments, so that another signature is no other function.
names = {symbol: (name if symbol.startswith("__Z") else symbol[1:]).split("(")[0]
         for symbol, name in zip(symbols, plain.splitlines())}
strong = Counter(symbol for _, weak, symbol in defined if not weak and symbol != "_main")
if twice := [symbol for symbol, count in strong.items() if count > 1]:
    raise SystemExit(f"{target} defines twice: {twice}")
recovered = {names[symbol] for path, _, symbol in defined if compiled[path].startswith(("src/", "sdk/"))}
for path, weak, symbol in defined:
    name, source = names[symbol], compiled[path]
    if name not in sources or source.startswith(("src/", "sdk/")):
        continue
    # An inline function of the game's headers has a copy in each object.
    if weak and name in recovered:
        continue
    if name in recovered:
        raise SystemExit(f"{source} defines {name} a second time")
    if not (source in ADAPTERS and sources[name].startswith("sdk/") or name in OWN.get(source, "").split()
            or not plays and name in STAND_INS.get(source, "").split()):
        raise SystemExit(f"{source} stands in for {name} of {sources[name] or 'the game'}")

executable = build / target
if target == "ngb_app":
    executable = build / "NGB.app/Contents/MacOS/NGB"
    strings = subprocess.check_output(["strings", "-a", executable], text=True)
    if found := re.search(r".*NGB_TEST.*", strings):
        raise SystemExit(f"The app has a setting of a test: {found[0]}")
    if "_getenv" in subprocess.check_output(["nm", "-u", executable], text=True).split():
        raise SystemExit("The app reads the environment")
# macOS has calls with the names of the Xbox's network calls, and the linker
# would bind to them unasked.
undefined = subprocess.check_output(["nm", "-u", executable], text=True).split()
network = {f"_{name}" for name in (
    "accept", "bind", "connect", "getsockname", "getsockopt", "listen", "recv", "recvfrom",
    "select", "send", "sendto", "setsockopt", "shutdown", "socket")}
if bound := sorted(name for name in undefined if name.partition("$")[0] in network):
    raise SystemExit(f"{target} calls macOS for {bound}")
# Only frame_loop steps a frame. A test that called the step itself would leave
# out the picture, the blanks and the frame count.
if "__Z15frame_game_stepv" in subprocess.check_output(["nm", "-gU", executable], text=True).split():
    raise SystemExit(f"{target} lets others step a frame")
if target == "source_disc":
    check_entries(build)
link = (build / f"{target}.map").read_text(errors="replace")
if "# Arch: arm64" not in link:
    raise SystemExit("Expected an arm64 link map")
objects = link.split("# Object files:")[1].split("# Sections:")[0]
live = link.split("# Symbols:")[1].split("# Dead Stripped Symbols:")[0]
linked = {}
for number, path in re.findall(r"^\[\s*(\d+)\]\s+(.+)$", objects, re.M):
    if (path == "linker synthesized" or path.endswith(".tbd") or path.startswith("/usr/lib/")
            or "/libboost_context.a(" in path or "/libclang_rt.osx.a(" in path):
        continue
    # A member of an archive has lost its folder.
    library, _, member = path.rstrip(")").rpartition("/")[2].rpartition(".a(")
    made = (f"CMakeFiles/{library.removeprefix('lib')}.dir/", f"/{member}") if library else ("", path)
    linked[number] = next((source for other, source in compiled.items()
                           if made[0] in other and other.endswith(made[1])), None)
    if not linked[number]:
        raise SystemExit(f"No command compiles {path}")
# The live names and their suppliers, from the arm64 ld map.
reached = {(names.get(symbol), linked.get(number))
           for number, symbol in re.findall(r"\[\s*(\d+)\]\s+(\S+)$", live, re.M)}
sources.update((name, device) for device, supplied in DEVICES.items() for name in supplied.split())
wanted = set((PLAYED if plays else REACHED[target]).split())
if missing := sorted(f"{name} of {sources.get(name)}" for name in wanted if (name, sources.get(name)) not in reached):
    raise SystemExit(f"{target} does not reach {missing}")
print(f"{target} reaches {len(wanted)} places in {len(linked)} objects")
recovered = [build / path for path, source in compiled.items() if source.startswith(("src/", "sdk/"))]
# The float functions round before the game uses the result, and an optimized
# build merges some of them. platform/arm_math.h supplies the game's instead.
# The C units take a double and round it once themselves.
called = subprocess.check_output(["nm", "-u", *recovered], text=True).split()
rounded = re.compile(r"_(a?(sin|cos|tan)|atan2|exp2?|log(2|10)?|pow)f|___(sincosf?_stret|exp10f?)")
if early := sorted({name for name in called if rounded.fullmatch(name)}):
    raise SystemExit(f"{target}'s recovered objects call {early}")
# A conversion of a float to an unsigned number gives 0 below zero. The Xbox
# keeps the low bits, and FLOAT_WORD does here. An optimized build can hide a
# plain cast behind a signed instruction, so check a Debug build too. Two of the
# exceptions round channels held between 0 and 1. The third is the clock of the
# ADX library's renderer for no sound device, which counts up from 0. The last
# is the place in a rolloff curve, which begins at 0. The game sets no curve.
clamped = ("/sdk/d3d8/pixel_shader_constant.cpp.o", "/src/render/color_unit_up.cpp.o", "/sdk/adx/rnadmy.c.o",
           "/sdk/dsound/hrtf.cpp.o")
converting = [path for path in recovered if not str(path).endswith(clamped)]
code = subprocess.check_output(["objdump", "-d", "--no-show-raw-insn", *converting], text=True)
for line in code.splitlines():
    if ":\tfile format" in line:
        converting = line.split(":\t")[0]
    elif "\tfcvtzu" in line:
        raise SystemExit(f"FLOAT_WORD is missing in {converting}")
