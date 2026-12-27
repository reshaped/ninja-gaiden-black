"""Start each map at each of its entry stages, one process a start, and group the stops.

These starts are synthetic. The test chooses the difficulty, chapter, map, stage and
place from the game's own tables. None of them is play, a route or progress through
the campaign. A start that ends well shows that nothing stopped the port, and not
that anything it ran did the right thing.
"""

import argparse
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

STOPPED = 70  # native/platform/stop.h
# find_starts in synthetic_starts.cpp says what makes a start each of these.
KINDS = ("default", "link", "crossing", "saved", "listed", "mission", "object")
# The kinds whose player starts at a place that belongs to the entry stage.
PLACED = ("default", "link", "saved", "object")
RAN = ("stage handler", "piece kind", "event", "unit", "scene", "movie", "map in use", "stage in use",
       "player's stage")
COLUMNS = ("difficulty", "kind", "chapter", "map", "stage", "place", "outcome", "status", "entered on", "entry stage",
           "player in stage", "from its place", "turns", "turns of the play step", "turns steered",
           "turns in a loaded stage", "most units", *RAN, "draws", "player from rooms", "farthest from rooms",
           "cause", "functions")
# These only report a stop or count a call. They say nothing about where it was.
PASSING = re.compile(r"unexpected_device_call|stop_on_bad_access|(int )?watched_")

parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument("program", type=Path)
parser.add_argument("disc", type=Path)
parser.add_argument("--out", type=Path, required=True, help="a folder outside Git for the output and tables")
parser.add_argument("--difficulty", type=int, action="append", choices=range(5), help="1 if left out")
parser.add_argument("--kind", action="append", choices=KINDS[:-1],
                    help="default, link, crossing and saved if left out")
parser.add_argument("--map", type=int, action="append", help="only these maps")
parser.add_argument("--start", action="append", metavar="DIFFICULTY-CHAPTER-MAP-STAGE-PLACE",
                    help="only these starts, of any kind. The place can be object-KIND, which no list has")
parser.add_argument("--stopped-in", type=Path, action="append", metavar="TABLE",
                    help="only the starts that stopped in an earlier starts.tsv")
parser.add_argument("--same-as", type=Path, metavar="TABLE",
                    help="require the same starts and results as an earlier starts.tsv")
parser.add_argument("--subset", action="store_true", help="allow --same-as to have additional starts")
parser.add_argument("--jobs", type=int, default=2)
parser.add_argument("--seconds", type=int, default=600, help="the most that one start may take")
parser.add_argument("--check", action="store_true",
                    help="require every requested map at each difficulty and check every selected start")
parser.add_argument("--drew", action="append", default=[], metavar="NAME",
                    help="with --check, fail unless some start has a count of these in its draws")
parser.add_argument("--drew-on", nargs=2, action="append", default=[], metavar=("MAP", "NAME"),
                    help="with --check, require this draw on the specified map at each difficulty")
parser.add_argument("--at-place", action="store_true",
                    help="with --check, fail if a player is over a metre from the start's place when play begins")
options = parser.parse_args()
if options.subset and not options.same_as:
    parser.error("--subset requires --same-as")
if (options.drew or options.drew_on) and not options.check:
    parser.error("draw requirements need --check")
program = options.program.resolve()


def listing(difficulty):
    text = subprocess.run([program, options.disc, "--synthetic-starts", str(difficulty)],
                          check=True, capture_output=True, text=True).stdout
    rows = defaultdict(list)
    for line in text.splitlines():
        kind, *row = line.split("\t")
        rows[kind].append(tuple(row))
    return [(difficulty, *row) for row in rows["start"]], rows["map"], rows["handler"]


def cause_of(report):
    """Name a stop by its cause, without the numbers that vary, and the nearest functions."""
    lines = report.splitlines()
    place = next((i for i, line in enumerate(lines)
                  if line.startswith(("The game was ", "The game had no tasks", "Another thread stopped"))), None)
    if not place:
        return "no report", lines[-1] if lines else ""
    cause = lines[place - 1].replace("libc++abi: terminating due to uncaught exception of type ", "")
    cause = re.sub(r"0x[0-9a-f]+|\b\d+\b", "N", cause)
    stack = [re.sub(r"\(anonymous namespace\)::|\(.*| \+ \d+$", "", line.strip())
             for line in lines[place:] if line.startswith("  ")]
    stack = [name for name in stack if name and not PASSING.match(name)]
    return cause, " < ".join(stack[:4])


def run(start):
    difficulty, _, *place = start
    command = [program, options.disc, "--synthetic-start", str(difficulty), *place]
    name = "-".join([str(difficulty), *place])
    # A start that was only too slow gets one more try, as the machine may be busy.
    for attempt in range(2):
        with TemporaryDirectory() as folder:
            environment = {**os.environ, "NGB_TEST_READ_POLLS": "2", "TMPDIR": folder}
            with open(options.out / f"{name}.out", "w") as out, open(options.out / f"{name}.err", "w") as err:
                try:
                    status = subprocess.run(command, stdout=out, stderr=err, env=environment,
                                            timeout=options.seconds).returncode
                    break
                except subprocess.TimeoutExpired:
                    status = None
            if not attempt:
                for suffix in ("out", "err"):
                    (options.out / f"{name}.{suffix}").replace(options.out / f"{name}.timeout.{suffix}")
    rows = [line.split("\t") for line in (options.out / f"{name}.out").read_text(errors="replace").splitlines()]
    last = {row[0]: row[1:] for row in rows}
    result = dict(zip(COLUMNS, start), ran=defaultdict(list), status=status, stop=("", ""), retried=attempt)
    result.update(zip(("entered on", "entry stage", "player in stage", "at", "from its place"),
                      last.get("handover", [])))
    result["draws"] = " ".join(last.get("draws", []))
    for row in rows:
        if row[0] == "ran":
            result["ran"][row[1]].append(row[2])
    for kind in RAN:
        result[kind] = len(result["ran"][kind])
    # How far the player, and the other unit that went farthest, were from every loaded room.
    away = {row[1]: float(row[2]) for row in rows if row[0] == "farthest" and row[2] != "none"}
    result["player from rooms"] = away.pop("player", "")
    if away:
        unit = max(away, key=away.get)
        result["farthest from rooms"] = f"{unit} {away[unit]}"
    if "ended" in last:
        ended, *counts = last["ended"]
        result.update(zip(COLUMNS[COLUMNS.index("turns"):], counts))
    else:
        result.update(zip(("turns", "turns of the play step", "turns in a loaded stage"), last.get("at", ["0"] * 3)))
    if status == 0 and "ended" in last:
        nowhere = ended == "whole pattern" and result["turns in a loaded stage"] == "0"
        result["outcome"] = "whole pattern in no stage" if nowhere else ended
        return result
    result["outcome"] = ("time limit" if status is None else "stopped in the teardown" if "ended" in last
                         else "stopped after the handover" if "handover" in last else "stopped while loading")
    report = (options.out / f"{name}.err").read_text(errors="replace")
    result["cause"], result["functions"] = result["stop"] = (
        cause_of(report) if status == STOPPED else (f"status {status}", ""))
    return result


def name_starts(results):
    chapters = defaultdict(list)
    for result in results:
        place = result["difficulty"], int(result["map"]), result["stage"], result["place"], result["kind"]
        chapters[place].append(int(result["chapter"]))
    return "\n  ".join(f"difficulty {difficulty} map {number} stage {stage} place {place}, {kind}, in chapter "
                       + " ".join(map(str, sorted(listed)))
                       for (difficulty, number, stage, place, kind), listed in sorted(chapters.items()))


def read_table(table):
    names, *rows = [line.split("\t") for line in table.read_text().splitlines()]
    return names, {(int(row[0]), *row[1:6]): dict(zip(names, row)) for row in rows}


def stopped_in(table):
    return {start for start, row in read_table(table)[1].items() if row["outcome"].startswith("stopped")}


def changes(table):
    """Compare identities before comparing observations."""
    names, before = read_table(table)
    if tuple(names) != COLUMNS:
        raise SystemExit(f"{table} has other columns")
    selected = set(starts)
    if not options.subset:
        for start in sorted(before.keys() - selected):
            yield f"Missing start: {start}"
    for start in sorted(selected - before.keys()):
        yield f"Unexpected start: {start}"
    met = 0
    for result in results:
        if row := before.get(tuple(result[column] for column in COLUMNS[:6])):
            met += 1
            for column in COLUMNS[6:]:
                if (now := str(result.get(column, ""))) != row[column]:
                    yield f"{name_starts([result])}: {column} {now!r}, not {row[column]!r}"
    print(f"\nCompared {met} of {len(results)} starts with {table}")
    if not met:
        yield "no start is in both"


options.out.mkdir(parents=True, exist_ok=True)
starts, handlers, left_out = [], set(), {}
again = set().union(*map(stopped_in, options.stopped_in)) if options.stopped_in else None
if again is not None:
    options.kind = options.kind or KINDS
    options.difficulty = options.difficulty or sorted({start[0] for start in again})
named = {(int(start[0]), *start[1:]) for start in (text.split("-", 4) for text in options.start or ())}
if named:
    options.kind = options.kind or KINDS
    options.difficulty = options.difficulty or sorted({start[0] for start in named})
    starts += [(difficulty, "object", *place) for difficulty, *place in sorted(named) if place[3].startswith("object-")]
difficulties = sorted(set(options.difficulty or [1]))
for difficulty in difficulties:
    listed, maps, known = listing(difficulty)
    handlers.update(known)
    left_out[difficulty] = {number for number, in maps} - {start[3] for start in listed if start[1] != "mission"}
    starts += [start for start in listed if start[1] in (options.kind or KINDS[:4])
               and (not options.map or int(start[3]) in options.map) and (again is None or start in again)
               and (not named or (start[0], *start[2:]) in named)]
selected = {(start[0], *start[2:]) for start in starts}
if missing := named - selected:
    raise SystemExit(f"Missing named starts: {sorted(missing)}")
if options.check:
    required = {(level, number) for level in difficulties for number in options.map or ()}
    found = {(start[0], int(start[3])) for start in starts}
    print(f"Selected difficulty and map pairs: {sorted(found)}", flush=True)
    if missing := required - found:
        raise SystemExit(f"Missing required difficulty and map pairs: {sorted(missing)}")
if not starts:
    raise SystemExit("No start matches")
results = []
with ThreadPoolExecutor(options.jobs) as pool:
    for result in pool.map(run, starts):
        results.append(result)
        print(f"[{len(results)}/{len(starts)}]", *(f"{key} {result[key]}" for key in COLUMNS[:6]),
              f"-> {result['outcome']} after {result['turns']} turns", flush=True)

with open(options.out / "starts.tsv", "w") as table:
    print(*COLUMNS, sep="\t", file=table)
    for result in results:
        print(*(result.get(column, "") for column in COLUMNS), sep="\t", file=table)

used = {kind: Counter(name for result in results for name in result["ran"][kind]) for kind in RAN}
placed = {kind: Counter(name for result in results if result["kind"] in PLACED for name in result["ran"][kind])
          for kind in RAN}
with open(options.out / "ran.tsv", "w") as table:
    print("kind", "name", "starts", "starts placed in the entry stage", sep="\t", file=table)
    for kind in RAN:
        names = {name for of, name in handlers if of == kind} | set(used[kind])
        for name in sorted(names, key=lambda name: [(part.isdigit(), int(part) if part.isdigit() else 0, part)
                                                    for part in name.split()]):
            print(kind, name, used[kind][name], placed[kind][name], sep="\t", file=table)

print(f"\nSynthetic starts: {len(results)}")
print(f"Completed after a timeout: {sum(r['retried'] and r['status'] == 0 for r in results)}")
for (kind, outcome), count in sorted(Counter((result["kind"], result["outcome"]) for result in results).items()):
    print(f"  {count} {kind}, {outcome}")
print(f"Ran in at least one start, and in one that places the player in its entry stage ({', '.join(PLACED)}):")
for kind in RAN:
    # The word after a stage's number is the call that the handler answers.
    calls = defaultdict(set)
    for of, name in handlers:
        if of == kind:
            calls[kind].add(name)
            if kind == "stage handler":
                calls[f"  {name.split()[1].replace('after', 'after step')}"].add(name)
    for title, known in calls.items() or [(kind, set(used[kind]))]:
        print(f"  {len(known & set(used[kind]))}, {len(known & set(placed[kind]))}"
              f"{f' of {len(known)} in the table' if calls else ''}, {title}")
stages = {result["stage"] if result["stage"] != "none" else result.get("entered on") for result in results} - {None}
unused = sorted(map(int, stages - set(used["stage in use"])))
print(f"Stages named by a start: {len(stages)}. In use at the end of no turn: {len(unused)}, {unused}")
for difficulty, missing in left_out.items():
    print(f"Maps with a file that no campaign start uses at difficulty {difficulty}: {len(missing)}")
groups = defaultdict(list)
for result in results:
    if result["stop"][0]:
        groups[result["stop"]].append(result)
for (cause, functions), stopped in sorted(groups.items(), key=lambda item: -len(item[1])):
    print(f"\n{len(stopped)} stopped: {cause}\n  {functions}\n  {name_starts(stopped)}")
print(f"\nThe tables are in {options.out}")

if options.same_as and (changed := list(changes(options.same_as))):
    raise SystemExit("Changed:\n  " + "\n  ".join(changed))
if options.check:
    for result in results:
        # A map whose events all wait for the story still has to run these.
        missing = [kind for kind in ("stage handler", "piece kind", "unit", "player's stage") if not result[kind]]
        astray = result["kind"] in PLACED and result.get("player in stage") != result.get("entered on")
        # The first turn may let the player fall a little or stand on a slope.
        astray |= options.at_place and float(result.get("from its place", 0)) > 1
        if result["outcome"] != "whole pattern" or missing or astray or not re.match(r"strips [1-9]", result["draws"]):
            raise SystemExit(f"{result['kind']} start of map {result['map']}: {result['outcome']}, "
                             f"nothing for {missing}, entered on {result.get('entered on')} with the player in "
                             f"{result.get('player in stage')}, {result.get('from its place')} m from the start's "
                             f"place, {result['draws'] or 'no draws'}")
    if not used["event"]:
        raise SystemExit("No event began")
    def drew(result, name):
        return re.search(rf"(^| ){re.escape(name)} [1-9]", result["draws"])

    for name in options.drew:
        if not any(drew(result, name) for result in results):
            raise SystemExit(f"No start drew any {name}")
    for number, name in options.drew_on:
        for level in difficulties:
            if not any(drew(result, name) for result in results
                       if result["difficulty"] == level and result["map"] == number):
                raise SystemExit(f"No {name} on map {number} at difficulty {level}")
