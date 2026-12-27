"""Fail or delay a read on the way through the link between two maps.

A failed read of the disc's copy on the utility drive is made again from the
disc, and the change goes on. A failed read of the disc ends the session with
the game's own notice, before anybody plays on. Up to there every turn has to be
the one of a change that goes well, so the failure costs the player nothing and
takes no random number. A read that is only late holds the change up, however
long it takes, and is named after ten seconds.

Each run gets a copy of a synthetic start. The saved game has to be as it was,
and has to work once the drive does.
"""

import re

from link_runs import CHANGE, START, STOPPED, copies, games, run
from traces import rows, same

LINK, SWITCH = ("--synthetic-link-fault", START), ("--synthetic-change-fault", CHANGE)
# Two runs with the same reads take the same turns.
SAME = {"NGB_TEST_READ_POLLS": "2", "NGB_TEST_TRACE": "1"}
READ = r"d:\\\S+ member \d+ sector \d+"


def seed(turn):
    return re.search(r" seed \w+ ", turn)[0]


with copies() as copy:
    def fail(way, file, answer, **environment):
        mode, start = way
        profile = copy(start)
        before = games(profile)
        said, turns = run(mode, profile, file, answer, **environment)
        if len(before) != 1 or games(profile) != before:
            raise SystemExit("The change wrote to the saved game")
        if answer == "late" and not re.search(f"still waits after ten seconds: {READ}", said):
            raise SystemExit("Nothing said which read was late")
        ends = file in ("map", "stage") and answer == "error"
        # The trace goes on for the pictures that the notice stays up.
        notices = rows(said.splitlines(), "SYNTHETIC notice")
        if len(notices) != ends:
            raise SystemExit("The game took the wrong way out")
        return profile, turns[:-int(notices[0]["pictures"])] if ends else turns

    for way in LINK, SWITCH:
        _, good = fail(way, "nothing", "error", **SAME)
        for file in "map", "stage":
            broken, bad = fail(way, file, "error", **SAME)
            # In the last turn the notice came. No task after the read takes a
            # random number, so this turn has to have taken all of its own.
            last = len(bad) - 1
            if not 1000 < last < len(good):
                raise SystemExit(f"{last} turns before the notice")
            same(good[:last], bad[:last], "The failure changed the game")
            if seed(bad[last]) != seed(good[last]):
                raise SystemExit("The failure took a random number")
            print(f"SYNTHETIC START, {last} turns were the same up to the notice")
        # The same profile in a new process, with a drive that works.
        if way is LINK:
            run("--synthetic-link", broken)
        else:
            run(way[0], broken, "nothing", "error")
        fail(way, "copy", "error")
        fail(way, "map", "late")

    # A test with paced reads must not wait that long. It stops and says which
    # read it was.
    for mode, start in LINK, SWITCH:
        said, _ = run(mode, copy(start), "map", "late", status=STOPPED, NGB_TEST_READ_POLLS="2")
        if not re.search(f"read never finished: {READ}", said):
            raise SystemExit("The run stopped for another reason")
