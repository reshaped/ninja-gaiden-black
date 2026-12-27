"""Go through the link several times, and lose beyond it.

Continue has to go back to the map of the save, on either side of the link. A
game without a save starts over. Each run gets a copy of a synthetic start, once
at the disc's own pace and once with slow reads.
"""

from link_runs import BEYOND, START, copies, run

with copies() as copy:
    for pace in {}, {"NGB_TEST_READ_POLLS": "20", "NGB_TEST_READ_SEED": "1"}:
        run("--synthetic-link-repeat", copy(START), **pace)
        run("--synthetic-link-defeat", copy(START), **pace)
        run("--synthetic-link-defeat", copy(BEYOND), **pace)
        run("--synthetic-link-retry", copy(None), **pace)
