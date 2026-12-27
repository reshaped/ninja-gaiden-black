"""Follow the link and come back with 0, 1 and 3 pictures built on each turn.

Reads are slow and take the same time in each run. Every turn has to be the same,
so taking a picture changes neither the change of the map nor what comes after.
"""

from link_runs import SLOW, START, copies, run
from traces import same

with copies() as copy:
    def link(**pictures):
        return run("--synthetic-link", copy(START), **SLOW, NGB_TEST_TRACE="1", **pictures)[1]

    first = link()
    if not first:
        raise SystemExit("The run printed no trace")
    for pictures in "1", "3":
        same(first, link(NGB_TEST_PICTURES=pictures), f"{pictures} pictures changed the game")
    print(f"SYNTHETIC START, {len(first)} turns were the same with 0, 1 and 3 pictures")
