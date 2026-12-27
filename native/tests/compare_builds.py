"""Play one route in two builds and compare the state the game reaches each turn.

    python3 native/tests/compare_builds.py [--allow-different-sources] BUILD OTHER DISC [ROUTE...]

The route is --connected unless given. BUILD and OTHER are the build
directories of a Debug and a Release build of the same sources. Both are brought
up to date first. Nothing is stored between runs. The exit status is 77 when
OTHER has not been built.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
from itertools import zip_longest
from pathlib import Path
import re
import subprocess

from traces import finish

SKIPPED = 77
LIMIT = 1700
FIELDS = {"seed", "units", "poses", "infos", "events", "loads", "blanks", "busy",
          "player"}


def fields(line):
    """Return a trace line's values by name.

    A name that FIELDS lacks is compared as part of the field before it.
    """
    found = {}
    for word in line.split()[2:]:
        if word in FIELDS:
            values = found[word] = []
        else:
            values.append(word)
    return found


def cached(build, name):
    cache = (build / "CMakeCache.txt").read_text()
    return re.search(rf"^{name}:\w+=(.*)$", cache, re.M)[1]


def sources(build):
    root = Path(cached(build, "CMAKE_HOME_DIRECTORY")).resolve()
    try:
        git = subprocess.run(["git", "-C", root, "rev-parse", "HEAD"], capture_output=True, text=True)
        revision = git.stdout.strip() if git.returncode == 0 else "unknown"
    except FileNotFoundError:
        revision = "unknown"
    print(f"{build} builds {root} at {revision}", flush=True)
    return root, revision


def play(build):
    """Return a run's printed lines and its trace, one dictionary a turn."""
    run = finish([build / "source_disc", options.disc, *(options.route or ["--connected"])], build, LIMIT,
                 NGB_TEST_READ_POLLS="2", NGB_TEST_TRACE="1", NGB_TEST_SOUND="1", NGB_TEST_STREAMS="1")
    if run.returncode:
        raise SystemExit(f"{build} exited with {run.returncode}\n{run.stderr[-2000:]}")
    turns = [fields(line) for line in run.stderr.splitlines() if line.startswith("Trace ")]
    # What each stream and each sound of a bank told the game, and what sounded, with a number
    # for all the samples.
    sound = [line for line in run.stderr.splitlines()
             if line.startswith(("Streams", "bank sound\t", "stream\t", "mix\t"))]
    return run.stdout.splitlines() + sound, turns


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--allow-different-sources", action="store_true")
parser.add_argument("builds", type=Path, nargs=2)
parser.add_argument("disc", type=Path)
parser.add_argument("route", nargs=argparse.REMAINDER)
options = parser.parse_args()
builds = [path.resolve() for path in options.builds]
if builds[0] == builds[1] or not (builds[1] / "source_disc").exists():
    print(f"No other source_disc in {builds[1]}")
    raise SystemExit(SKIPPED)
kinds = [cached(build, "CMAKE_BUILD_TYPE") for build in builds]
if sorted(kinds) != ["Debug", "Release"]:
    raise SystemExit(f"Expected a Debug and a Release build, not {kinds}")
if len(set(map(sources, builds))) != 1 and not options.allow_different_sources:
    raise SystemExit("The builds use different sources. Pass --allow-different-sources to compare them.")
for build in builds:
    ninja = cached(build, "CMAKE_MAKE_PROGRAM")
    made = finish([ninja, "-C", build, "source_disc"], f"The build of {build}", LIMIT)
    if made.returncode:
        raise SystemExit(f"{build} did not build\n{made.stdout[-2000:]}{made.stderr[-2000:]}")
with ThreadPoolExecutor() as pool:
    (said, first), (other_said, second) = pool.map(play, builds)
if not first:
    raise SystemExit("The route traced no turns")
failed = False
for name in first[0]:
    turns = [i for i, (a, b) in enumerate(zip(first, second), 1) if a[name] != b[name]]
    if turns:
        failed = True
        i = turns[0] - 1
        print(f"{name} differ on {len(turns)} turns from turn {turns[0]}: "
              f"{kinds[0]} {' '.join(first[i][name])}, {kinds[1]} {' '.join(second[i][name])}")
if len(first) != len(second):
    failed = True
    print(f"{kinds[0]} took {len(first)} turns and {kinds[1]} took {len(second)}")
for line, other in zip_longest(said, other_said):
    if line != other:
        failed = True
        print(f"{kinds[0]} printed: {line}\n{kinds[1]} printed: {other}")
        break
if failed:
    raise SystemExit("The two builds played different games")
print(f"Both builds played the same {len(first)} turns")
