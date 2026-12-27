"""Force each kind of stop in a child process and check its one report.

With a second argument --events and a profile, go through the synthetic starts
on maps whose events run past their file instead.
"""

from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

from traces import finish

STATUS = 70
program = Path(sys.argv[1])
disc = sys.argv[2:3]
LIMIT = 550 if "--events" in sys.argv else 110 if program.name == "source_disc" else 50

# Each case has the lines of its report, then functions that its stack must name
# in this order. Every number of the synthetic game differs from a fresh one.
WORLD = r"Mode 5, map 7, stage 28, "
GAME = WORLD + "scene 3, published script offset 0x4"
FILE = r"Last device operation: read of file 915"


def task(slot, function, when=r"turn 0, step \d+"):
    return rf"The game was in task {slot}, \(anonymous namespace\)::{function}\(\), {when}"


# Where the game is when another thread stops is a matter of luck.
def beside(slot, function, when):
    return rf"The game was (in task {slot}, \(anonymous namespace\)::{function}\(\)|between tasks), {when}"


def cause(kind, message):
    return rf"libc\+\+abi: terminating due to uncaught exception of type {kind}: {message}"


SCENE = task(4, "stopping_task", "turn 41, step 1")
LATER = task(4, "stopping_task", "turn 41, step 2")
CHECK = r"Assertion failed: \(stages\[2\]\.id == 29\), function fail_check, file stops\.cpp, line \d+\."
BESIDE = "Another thread stopped, and held the game"
FRESH = r"Mode 0, no map, no stage, no scene"
# The title over its own map, in the one turn that the run names.
TITLE = r"Mode 0, map 169, no stage, no scene"
AT = r"turn {turn}, step \d+"
BLEND = cause(r"ngb::Unsupported", "Invalid or unsupported draw destination blend 0")
READ = r"Last device operation: read of file {file}"
CASES = {
    "source_scene": {
        "exception": ([cause(r"std::runtime_error", "forced exception"), SCENE, GAME, FILE],
                      ["throw_error", "stopping_task"]),
        # Thrown on another thread while the task goes on. Which functions a
        # queue leaves on its stack is up to the system.
        "queue": ([cause(r"\(anonymous namespace\)::BesideGame", "the game was held"), BESIDE,
                   beside(4, "stopping_task", r"turn 41, step \d+"), GAME, FILE], []),
        # Thrown inside the C++ library, after another task has ended.
        "library": ([cause(r"std::invalid_argument", "stoi: no conversion"), LATER, GAME, FILE],
                    ["parse_number", "stopping_task"]),
        # A scene that stops before its script is found.
        "scene": ([cause(r"std::runtime_error", "no scene is bound for 0x0, in no loaded file"), SCENE,
                   WORLD + "scene 5, script not in place", FILE], ["scene_start", "start_scene", "stopping_task"]),
        # An optimized build leaves sound_bank_find off the stack.
        "bank": ([r"scene 4 lists no sound bank", SCENE, GAME, FILE],
                 ["scene_sound_bank", "find_scene_bank", "stopping_task"]),
        "carrier": ([r"task 4 effect \d+ on unit 3 without a carrier", SCENE, GAME, FILE],
                    ["effect_deflect_s_aru_start", "deflect_uncarried", "stopping_task"]),
        # The new game's reset has cleared the map and the stage.
        "online": ([r"online level in map 9 has no title to save", SCENE, r"Mode 5, no map, no stage, .*", FILE],
                   ["play_begin", "begin_online_level", "stopping_task"]),
        "device": ([r"Unexpected device call __Z26D3DDevice_SetFlickerFilterj", SCENE, GAME, FILE],
                   ["call_device", "stopping_task"]),
        "binding": ([cause(r"std::out_of_range", r"no model is bound for file 915 \+ 16"), SCENE, GAME, FILE],
                    ["model_mesh", "miss_model", "stopping_task"]),
        "entry": ([cause(r"std::out_of_range", "file 915 has no motion command 3"), SCENE, GAME, FILE],
                  ["motion_command", "miss_command", "stopping_task"]),
        # A fault has no cause of its own on stderr. The function that ran comes first.
        "fault": ([r"(Bus error|Segmentation fault): \d+, at address 0x[0-9a-f]+", SCENE, GAME, FILE],
                  ["touch_device", "stopping_task"]),
        "trap": ([r"Trace/BPT trap: \d+, at address 0x[0-9a-f]+", SCENE, GAME, FILE], ["run_trap", "stopping_task"]),
        "assertion": ([CHECK, SCENE, GAME, FILE], ["fail_check", "stopping_task"]),
        # The same while the scheduler looks at a task that waits.
        "visit": ([CHECK, r"The game was between tasks, turn 41, step 4", GAME, FILE], ["fail_check", "force_stop"]),
        # The same with little of the task's stack left.
        "deep": ([CHECK, SCENE, GAME, FILE], ["fail_check", "fail_deep"]),
    },
    "source_profile": {
        "write": ([r"Assertion failed: \(profile\.revision\(\) == 2\), function force_profile_stop, "
                   r"file source_profile\.cpp, line \d+\.", r"The game had no tasks yet, turn 0, step 0", FRESH,
                   r"Last device operation: write of the settings"], ["force_profile_stop", "main"]),
    },
    "source_disc": {
        "picture": ([BLEND, task(14, "draw_unknown_blend", AT), TITLE, READ], ["source_blend", "draw_unknown_blend"]),
        # Outside a task, with an object whose teardown would abort first.
        "check": ([BLEND, rf"The game was between tasks, {AT}", TITLE, READ], ["source_blend", "check_picture"]),
        # A picture that Metal's queue refuses while the game goes on.
        "window": ([cause(r"std::invalid_argument", r"missing the frame around"), BESIDE,
                    beside(14, "submit_unknown_picture", r"turn \d+, step \d+"), TITLE, READ], []),
        "device": ([r"Assertion failed: \(D3D__pDevice->put == nullptr\), function fail_device, "
                    r"file disc_stops\.cpp, line \d+\.", task(14, "fail_device", AT), TITLE, READ], ["fail_device"]),
        "file": ([cause(r"std::runtime_error", r"no archive to open at d:\\none"),
                  task(14, "ask_outside_archives", AT), TITLE, READ],
                 ["ADXF_Open", "archive_file_request", "ask_outside_archives"]),
        # What a synthetic start looks for, each on its second turn.
        "unit": ([cause(r"std::runtime_error", "unit 3, object 5, is at no finite place on turn 2"),
                  task(14, "lose_unit", AT), TITLE, READ], ["observe", "lose_unit"]),
        "event": ([cause(r"std::runtime_error", "event 7 runs into the words of the next"),
                   task(14, "run_empty_event", AT), TITLE, READ], ["observe", "run_empty_event"]),
    },
}


def check(kind, arguments, expect):
    """expect takes the run's own output and gives the lines and the functions."""
    with TemporaryDirectory() as folder:
        result = finish([program, *disc, *arguments], kind, LIMIT, TMPDIR=folder)
    text = result.stderr
    # Before the output is printed, as a log can be shared.
    if str(Path.home()) in result.stdout + text:
        raise SystemExit(f"{kind}: a path in the home folder")
    print(f"-- {kind}, status {result.returncode}\n{text}", end="", flush=True)
    if result.returncode != STATUS:
        raise SystemExit(f"{kind}: status {result.returncode} instead of {STATUS}")
    if "The game ran on" in result.stdout + text:
        raise SystemExit(f"{kind}: the game ran on")
    if "ended_task" in text:
        raise SystemExit(f"{kind}: a function that did not lead to the stop")
    lines, functions = expect(result.stdout)
    report = text.splitlines()
    first = next((i for i, line in enumerate(report) if re.fullmatch(lines[0], line)), None)
    if first is None:
        raise SystemExit(f"{kind}: no line matches {lines[0]}")
    # The report ends the output and repeats nothing.
    if any(re.fullmatch(expected, line) for line in report[:first] for expected in lines):
        raise SystemExit(f"{kind}: part of the report came twice")
    report, stack = report[first:first + len(lines)], report[first + len(lines):]
    if len(report) < len(lines):
        raise SystemExit(f"{kind}: the report ends after {len(report)} lines")
    for expected, line in zip(lines, report):
        if not re.fullmatch(expected, line):
            raise SystemExit(f"{kind}: {line!r} does not match {expected}")
    for line in stack:
        if not re.fullmatch(r"  \S.* \+ \d+", line):
            raise SystemExit(f"{kind}: {line!r} after the report")
        if functions and re.search(rf"\b{functions[0]}\b", line):
            functions = functions[1:]
    if functions or len(stack) > 12:
        raise SystemExit(f"{kind}: {len(stack)} functions, without {functions}")
    return result.stdout


def expect_kind(kind, lines, functions):
    def expect(output, lines=lines):
        # A run with a profile says where it was.
        if (program.name != "source_scene") != ("Profile folder " in output):
            raise SystemExit(f"{kind}: the wrong place for its profile")
        for name, line in (("{file}", r"^Read file (\d+)$"), ("{turn}", r"^Stop at turn (\d+)$")):
            if found := re.search(line, output, re.M):
                lines = [line.replace(name, found[1]) for line in lines]
        return lines, functions
    return expect


EVENT_STOP = re.compile(r"^Event stop (\d+) of (\d+): map (\d+), file (\d+), event (\d+)$", re.M)


def expect_event(output):
    _, _, map, file, event = EVENT_STOP.search(output).groups()
    message = rf"pack at 48 \+ {event}: an event reaches the end of map file {file} without its conditions or its actions"
    return ([cause(r"std::runtime_error", message), r"The game was in task 1, map_task\(\), turn (\d+), step \d+",
             rf"Mode 5, map {map}, no stage, no scene", r"Last device operation: read of file \d+"],
            ["events_load", "map_change", "map_task"])


def check_events(profile):
    count, maps = 1, []
    while len(maps) < count:
        output = check(f"event stop {len(maps)}", ["--synthetic-events", str(len(maps)), profile], expect_event)
        index, count, map = (int(text) for text in EVENT_STOP.search(output).groups()[:3])
        if index != len(maps) or map in maps:
            raise SystemExit(f"event stop {index} on map {map} is not the next one")
        maps.append(map)
    print("Stopped at the events of maps", *maps)


if sys.argv[3:4] == ["--events"]:
    check_events(sys.argv[4])
else:
    if program.name == "source_scene":
        # Bound each process independently, including the case with no stderr.
        for kind in ("early", "locked"):
            try:
                result = subprocess.run([program, "--stop", kind], capture_output=True,
                                        text=True, timeout=10)
            except subprocess.TimeoutExpired:
                raise SystemExit(f"{kind}: still running after 10 seconds") from None
            if result.returncode != STATUS:
                raise SystemExit(f"{kind}: status {result.returncode} instead of {STATUS}")
            if kind == "locked" and not re.search(
                    r"Fatal signal \d+ 0x[0-9a-f]+ read of file 915", result.stderr):
                raise SystemExit(f"{kind}: missing emergency report: {result.stderr}")
    for kind, expected in CASES[program.name].items():
        check(kind, ["--stop", kind], expect_kind(kind, *expected))
