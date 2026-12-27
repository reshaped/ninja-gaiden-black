"""Follow the link between two maps and back, from one synthetic saved game.

link_runs.py makes the game: a New Game that is turned into the end of chapter
1. Each process here gets a copy of it and only a controller. The disc sets the
pace of the first. The next has every read ready at once, and the last has slow
ones. The last argument may name a folder for pictures.
"""

import sys

from link_runs import SLOW, START, copies, run

with copies() as copy:
    run("--synthetic-link", copy(START), *sys.argv[4:5])
    for pace in {"NGB_TEST_READ_POLLS": "0"}, SLOW:
        run("--synthetic-link", copy(START), **pace)
