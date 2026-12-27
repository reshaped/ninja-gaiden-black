"""Run a route without pictures and with one drawn on every turn, and compare every turn.

check_pictures.py source_disc disc route [--from profile] [directory to write the route's pictures to]
"""

import os
import sys

from traces import play, rows, same


# Why these routes leave out or change a draw today. Add a name only when it is
# known what a player then misses.
KNOWN = {
    # Drawn, but close to the eye Metal gives less of a depth bias than the chip.
    "D3DRS_ZBIAS",
    # A strip of a shadow buffer whose view has no width, for one turn.
    "D3DTS_PROJECTION",
    # What receives the shadows of that buffer, on the same turn. Nothing casts
    # one into it.
    "RECEIVER_CONSTANT_TEXELS",
    # A strip that the game draws while no draw queue runs.
    "strip on the screen outside of its queue",
}

command, folder = sys.argv[1:4], sys.argv[4:]
if folder[:1] == ["--from"]:
    command.append(folder[1])
    del folder[:2]


def run(what, *more, **pictures):
    turns, other = play([*command, *more], what, 3500, NGB_TEST_READ_POLLS="2", **pictures)
    return turns, rows(other, "picture"), rows(other, "lost")


os.environ.pop("NGB_TEST_PICTURES", None)
without, none, _ = run("The run without pictures")
pictured, some, lost = run("The run with pictures", *folder, NGB_TEST_PICTURES="1", NGB_TEST_DRAWN="1")
# The run names every 300th picture. The first is of turn 0.
if none or not some or len(some) < len(pictured) / 300:
    raise SystemExit(f"{len(none)} and {len(some)} pictures were named, in the runs without and with one on "
                     f"each of {len(pictured)} turns")
same(without, pictured, "The pictures changed the game")
if not any(int(picture["receivers"]) for picture in some):
    raise SystemExit("No picture had a shadow receiver")
new = {row["name"] for row in lost} - KNOWN
if new:
    raise SystemExit(f"Draws were left out or changed for new reasons: {sorted(new)}")
empty, unlit = ({row["turn"] for row in lost if row["name"] == name}
                for name in ("D3DTS_PROJECTION", "RECEIVER_CONSTANT_TEXELS"))
if unlit - empty:
    raise SystemExit(f"Shadows were lost on turns without an empty shadow buffer: {sorted(unlit - empty, key=int)}")
print(f"{len(without)} turns were the same with a picture drawn on each")
