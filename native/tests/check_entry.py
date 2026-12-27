"""Fail when a test of the disc enters the game anywhere but at xbox_main.

A run either boots the game or only reads content. So the tests, and the session
in native/app that they share with the app, may not call into the units that
start the game, build a map or begin play, but for the names below. Otherwise the next test that needs a stage could list the source's calls
again and leave one out, as the copy of the startup did that these tests once
had.
"""

from pathlib import Path
import re
import subprocess

STARTING = """
    system/main system/task
    game/startup game/systems_init game/boot game/main_loop game/restart
    game/modes game/menu_modes game/mode_files game/online_mode game/attract game/screens
    game/play_begin game/play_new game/play_reset game/play_end game/play game/world game/saved_game_reset
    file/directory file/loaded file/partition file/archive file/archive_hooks
    map/start map/task map/play map/switch map/frame map/stage_load map/end
    stage/build
    render/graphics render/frame_task render/draw_task
    sound/device sound/system
    """.split()

# What the tests may still name there, and which of them.
ALLOWED = {
    # The one way in.
    "xbox_main": "session",
    # Content without a game: the disc's directory and the parts of a map file.
    "directory_load": "source_disc",
    "archive_count": "source_disc",
    "map_file_sections_resolve": "source_disc disc_events",
    "events_reset": "disc_events",
    "unit_reset": "array_bounds disc_motion disc_swarms disc_menus",
    # Compared with the function that a slot runs, or used to find its slot.
    "game_main_loop": "disc_read disc_title",
    "map_task": "disc_read disc_starts",
    "play_task": "disc_encounter",
    "frame_task": "disc_pieces disc_records ink",
    "task_entry": "stop",
    # Isolated steps beside a booted game, between two of its turns.
    "kept_files_load": "array_bounds",
    # A task of the test's own asks for a file that is not there.
    "archive_file_request": "disc_stops",
    "task_state": "array_bounds disc_borrow synthetic_starts teardown disc_save disc_read disc_swarms disc_watch disc_pieces disc_records disc_movie disc_route disc_trail disc_glare disc_menus "
                  "disc_restart disc_retry disc_attract disc_stops disc_starts disc_title disc_link disc_fortress "
                  "profile_storage",
    # A look at which unit carries a number.
    "unit_find": "disc_link",
    "tasks_run": "array_bounds teardown disc_swarms disc_glare profile_storage",
    "task_start": "array_bounds disc_borrow teardown disc_records disc_stops disc_title profile_storage",
    "task_end": "teardown disc_records disc_stops",
    "frame_game_begin": "disc_read disc_watch disc_glare disc_pixels",
    "frame_rate_request_30": "disc_controls disc_title disc_flash_step disc_flash_ink",
    "frame_rate_request_60": "disc_controls disc_title disc_flash_step disc_flash_ink",
    "notice_fatal_show": "disc_title",
    # The end of a booted run.
    "units_and_stages_reset": "teardown disc_read",
    # The settings' own callers, over tasks and files that source_profile makes.
    "tasks_init": "profile_storage",
    "system_save_load": "profile_storage",
}

# Where the game stands belongs to the game. The two files of synthetic starts
# write over the request that play_begin has just made, and nothing else. In
# array_bounds.cpp they are fixtures without a game, which put back what was there.
STATE = """game_mode game_mode_running game_mode_before mode_files_state load_step_current load_step_state
    play_hold play_retried play_end map_current map_state map_starting map_next map_next_stage
    scene_current scene_state""".split()
WRITES = {"array_bounds.cpp": {"game_mode_running", "map_current", "scene_current"},
          "disc_starts.cpp": {"map_next", "map_next_stage", "play_end"},
          "synthetic_starts.cpp": {"map_next", "map_next_stage"}}


def functions(flag, line, path):
    """The names that nm lists for an object on lines of this form, without their arguments."""
    text = subprocess.check_output(["nm", "-C", flag, path], text=True)
    return {name.split("(")[0] for name in re.findall(rf"^{line}(\S.*)$", text, re.M)}


def check_entries(build):
    build = Path(build)
    objects = (build / "source_disc.map").read_text(errors="replace").split("# Sections:")[0]
    objects = re.findall(r"^\[\s*\d+\]\s+(CMakeFiles/\S+)\.o$", objects, re.M)
    starting = {}
    for unit in STARTING:
        path = next((path for path in objects if path.endswith(f"/src/{unit}.cpp")), None)
        if not path:
            raise SystemExit(f"source_disc does not link src/{unit}.cpp")
        starting |= dict.fromkeys(functions("-gU", r"[0-9a-f]+ T ", build / f"{path}.o"), unit)
    unused = {(name, test) for name, tests in ALLOWED.items() for test in tests.split()}
    wrong = []
    native = Path(__file__).resolve().parent.parent
    sources = {*native.glob("tests/*.h"), *native.glob("app/*.h"), *native.glob("platform/*.h")}
    for path in objects:
        if "/src/" in path or "/sdk/" in path:
            continue
        test = Path(path).stem
        sources.add(native / path.split(".dir/", 1)[1])
        for name in sorted(functions("-u", r"\s*", build / f"{path}.o") & starting.keys()):
            if (name, test) in unused:
                unused.remove((name, test))
            else:
                wrong.append(f"{Path(path).name} names {name} of src/{starting[name]}.cpp")
    if wrong:
        raise SystemExit("\n  ".join(["The disc's tests may enter the game only at xbox_main:", *wrong]))
    if unused:
        raise SystemExit(f"check_entry.py allows what no test uses: {sorted(unused)}")
    write = re.compile(rf"(?<![\w.>])({'|'.join(STATE)})\s*(?:(?:[-+*/%&|^]|<<|>>)?=(?!=)|\+\+|--)")
    for source in sorted(sources):
        asked = False
        for number, line in enumerate(source.read_text().splitlines(), 1):
            # A function's body begins with a brace of its own.
            asked = line != "{" and (asked or "require_synthetic(" in line)
            if not (found := write.search(line)):
                continue
            if found[1] not in WRITES.get(source.name, ()):
                raise SystemExit(f"{source.name}:{number} writes {found[1]}, which belongs to the game")
            if not asked and source.name != "array_bounds.cpp":
                raise SystemExit(f"{source.name}:{number} writes {found[1]} in any run")
