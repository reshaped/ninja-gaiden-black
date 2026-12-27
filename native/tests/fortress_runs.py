"""Play on from the first save point, one step of source_disc after another.

The arguments are source_disc, the disc, the folder of the saves, the step, the
save it starts from, the one it leaves and perhaps a folder for pictures. A step
starts from a copy of its save, and nothing but a controller reaches the next.
Without one the game is played up to the statue first. A step that leaves none
must not save.
"""

import contextlib
import os
import pathlib
import shutil
import sqlite3
import sys
import tempfile

from traces import finish

LIMIT = 3500


def run(mode, profile, *pictures):
    result = finish([*sys.argv[1:3], mode, str(profile), *pictures], mode, LIMIT)
    print(result.stdout, flush=True)
    if result.returncode:
        raise SystemExit(f"{mode} exited with {result.returncode}\n{result.stderr[-3000:]}")


def games(profile):
    with contextlib.closing(sqlite3.connect(profile)) as rows:
        return rows.execute("SELECT * FROM games").fetchall()


saves, step, before, after = pathlib.Path(sys.argv[3]), *sys.argv[4:7]
pictures = []
if len(sys.argv) > 7:
    os.makedirs(sys.argv[7], exist_ok=True)
    pictures = [sys.argv[7]]
with tempfile.TemporaryDirectory(prefix="ngb-fortress-") as folder:
    profile = pathlib.Path(folder) / "played.sqlite"
    if before:
        shutil.copyfile(saves / before, profile)
    else:
        run("--save", profile)
    start = games(profile)
    run(step, profile, *pictures)
    reached = games(profile)
    if len(start) != 1 or len(reached) != 1 or (start == reached) == bool(after):
        raise SystemExit(f"{step} went from {len(start)} saved games to "
                         f"{len(reached)}, and the last is "
                         f"{'the first' if start == reached else 'another'}")
    if after:
        shutil.copyfile(profile, saves / after)
