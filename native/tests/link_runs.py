"""Run source_disc from the synthetic starts of the link between two maps.

As a program, make those starts: check_link's save, one whose event follows the
link at once, and one saved beyond the link. The arguments are source_disc, the
disc and the folder to put them in.
"""

import contextlib
import os
import pathlib
import shutil
import sqlite3
import sys
import tempfile

from traces import finish

START, CHANGE, BEYOND = "link-start.sqlite", "link-change.sqlite", "link-beyond.sqlite"
STOPPED = 70  # ngb::stop_status
LIMIT = 1700 if __name__ == "__main__" else 3500
SLOW = {"NGB_TEST_READ_POLLS": "60", "NGB_TEST_READ_SEED": "1"}


def run(mode, profile, *words, status=0, **environment):
    """Return what a run prints, and the lines of its trace."""
    command = [*sys.argv[1:3], mode, str(profile), *words]
    name = " ".join([mode, *words, *(f"{k}={v}" for k, v in environment.items())])
    result = finish(command, name, LIMIT, **environment)
    turns, errors = [], []
    for line in result.stderr.splitlines():
        (turns if line.startswith("Trace ") else errors).append(line)
    if result.returncode != status:
        raise SystemExit("\n".join([f"{name} exited with {result.returncode}",
                                    *result.stdout.splitlines()[-25:], *errors[-25:]]))
    print(f"SYNTHETIC START, {name}")
    print(result.stdout, flush=True)
    return "\n".join([result.stdout, *errors]), turns


def games(profile):
    with contextlib.closing(sqlite3.connect(profile)) as rows:
        return rows.execute("SELECT * FROM games").fetchall()


@contextlib.contextmanager
def copies():
    """Give each run a copy of a start, so that none of them changes it."""
    with tempfile.TemporaryDirectory(prefix="ngb-link-") as folder:
        def copy(start):
            profile = pathlib.Path(folder) / f"{len(list(pathlib.Path(folder).iterdir()))}.sqlite"
            if start:
                shutil.copyfile(pathlib.Path(sys.argv[3]) / start, profile)
            return profile
        yield copy


if __name__ == "__main__":
    with copies() as copy:
        made = {}
        for start, mode in (START, "--synthetic-link-start"), (CHANGE, "--synthetic-change-start"):
            made[start] = copy(None)
            run(mode, made[start])
        made[BEYOND] = made[START].with_name(BEYOND)
        shutil.copyfile(made[START], made[BEYOND])
        run("--synthetic-link-save", made[BEYOND])
        for start, profile in made.items():
            shutil.copyfile(profile, pathlib.Path(sys.argv[3]) / start)
