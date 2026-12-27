"""Save at the first save point, then go on from it in processes of their own.

A copy of the profile refuses one write. The save in it must stay as it was and
still load. The next process saves over it, and the last one loads that save at
the rate that a window copies archives. The last argument may name a folder for
pictures.
"""

import os
import pathlib
import shutil
import sqlite3
import sys
import tempfile

from traces import finish


def run(mode, profile, *pictures, played=False):
    command = [sys.argv[1], sys.argv[2], mode, str(profile), *pictures]
    settings = {"NGB_TEST_PLAYED_COPY": "1"} if played else {}
    result = finish(command, mode, 3500, **settings)
    lines = result.stdout.splitlines()
    if result.returncode:
        raise SystemExit(f"{mode} exited with {result.returncode}\n" +
                         "\n".join(lines[-25:]) + f"\n{result.stderr[-3000:]}")
    print(f"{mode} {profile.name}: {lines[-1] if lines else ''}", flush=True)


def rows(profile):
    db = sqlite3.connect(f"file:{profile}?mode=ro", uri=True)
    try:
        return db.execute("SELECT * FROM games ORDER BY slot").fetchall()
    finally:
        db.close()


def copy(profile, name):
    other = profile.with_name(name)
    shutil.copyfile(profile, other)
    shutil.copyfile(f"{profile}.observed", f"{other}.observed")
    return other


def pictures(name):
    if len(sys.argv) < 4:
        return []
    folder = os.path.join(sys.argv[3], name)
    os.makedirs(folder, exist_ok=True)
    return [folder]


with tempfile.TemporaryDirectory(prefix="ngb-save-") as folder:
    profile = pathlib.Path(folder) / "saved.sqlite"
    run("--save", profile, *pictures("save"))
    saved = rows(profile)
    if len(saved) != 1:
        raise SystemExit(f"{len(saved)} games after one save")
    refused = copy(profile, "refused.sqlite")

    run("--continue", profile, *pictures("continue"))
    if rows(profile) != saved:
        raise SystemExit("Defeat or its continue changed the saved game")

    # A copy from before the defeat above, which the settings remember.
    stale = copy(refused, "stale.sqlite")
    run("--stale-continue", stale)
    if rows(stale)[0][0] != 0 or rows(stale) == saved:
        raise SystemExit("The other session's save is gone")

    run("--refused-save", refused)
    if rows(refused) != saved:
        raise SystemExit("The refused write changed the saved game")

    run("--save-over", refused)
    over = rows(refused)
    if len(over) != 1:
        raise SystemExit(f"{len(over)} games after a save over one")
    if over == saved:
        raise SystemExit("A save over the game left the old one")
    run("--continue", refused, played=True)
    if rows(refused) != over:
        raise SystemExit("Defeat or its continue changed the second save")
