"""Run a route with nobody listening and with every blank mixed, and compare the two.

Every turn must be the same, and so must all that the game can read at every blank: the
status, the loops and the samples played of each stream, and the status and the place of
each bank sound's buffer. A turn's trace has none of them.

The mixed run compares each blank with what the game asked for, by independent decoders.
This also checks which streams and which sounds of the banks were heard.

check_sound.py source_disc disc route [file...]
"""

import os
import sys

from traces import play, rows, same

TITLE = ["movie/4_vi_std_b.sfd", "music 90", "stream sound 92"]
ENTRY = ["movie/ninja_gaiden.sfd", "music 46", "stream sound 100", "music 46"]
# What the game plays on each route, in order.
STREAMS = {
    "--connected": [*TITLE, "music 92", *ENTRY, "music 11"],
    "--attract": TITLE,
    "--options": [*TITLE, "music 92"],
    "--menus": [*TITLE, "music 92", *ENTRY],
    "--combo": [*TITLE, "music 92", *ENTRY],
}

# Some of the bank sounds on a route: those of the menus, and in the fight those of the
# player, of the soldiers' blows and of the cuts that land. Those of the title, before the
# last movie, are left out. After the number come the turns since the first one, the blanks
# that heard it, its level in decibels, how much louder the right side was, and how it ends.
ENDED, STOPPED = "ended", "stopped"
BANKS = {
    "--options": (lambda sound: sound < 0x100, [
        (0x1, 0, 17, -29.5, -0.5, ENDED), (0x1, 32, 17, -29.5, -0.5, ENDED), (0x5, 64, 42, -21.7, 0.0, ENDED),
        (0x1, 118, 17, -29.5, -0.5, ENDED), (0x1, 120, 17, -29.5, -0.5, ENDED), (0x1, 122, 17, -29.5, -0.5, ENDED),
        (0x5, 124, 42, -21.7, 0.0, ENDED), (0x5, 146, 42, -21.7, 0.0, ENDED), (0x1, 168, 17, -29.5, -0.5, ENDED),
        (0x1, 171, 17, -29.5, -0.5, ENDED), (0x3, 174, 21, -28.0, -3.4, ENDED), (0x3, 195, 21, -28.0, -3.4, ENDED),
        (0x3, 216, 21, -28.0, -3.4, ENDED), (0x1, 295, 17, -29.5, -0.5, ENDED), (0x5, 337, 42, -21.7, 0.0, ENDED),
        (0x5, 410, 42, -21.7, 0.0, ENDED), (0x1, 462, 17, -29.5, -0.5, ENDED), (0x3, 504, 21, -28.0, -3.4, ENDED),
        (0x3, 525, 21, -28.0, -3.4, ENDED), (0x5, 603, 42, -21.7, 0.0, ENDED), (0x3, 645, 21, -28.0, -3.4, ENDED),
        (0x3, 647, 21, -28.0, -3.4, ENDED),
    ]),
    "--menus": (lambda sound: sound < 0x80, [
        (0x4, 0, 17, -21.0, 0.0, ENDED), (0x1, 22, 17, -29.5, -0.5, ENDED), (0x5, 26, 42, -21.7, 0.0, ENDED),
        (0x4, 88, 17, -21.0, 0.0, ENDED), (0x4, 135, 17, -21.0, 0.0, ENDED), (0x4, 159, 17, -21.1, 0.0, ENDED),
        (0x4, 226, 17, -21.0, 0.0, ENDED), (0x4, 254, 17, -21.1, 0.0, ENDED), (0x4, 299, 17, -21.0, 0.0, ENDED),
        (0x4, 323, 17, -21.0, 0.0, ENDED), (0x4, 370, 17, -21.1, 0.0, ENDED), (0x4, 393, 17, -21.0, 0.0, ENDED),
    ]),
    "--combo": (lambda sound: sound >> 24 in (0x21, 0x23, 0x40), [
        (0x2100001b, 0, 16, -30.5, 0.0, ENDED), (0x21000019, 68, 12, -26.3, 0.3, STOPPED),
        (0x2100001b, 129, 2, -49.0, 0.2, STOPPED), (0x4000c301, 218, 4, -23.6, 0.0, ENDED),
        (0x4000c300, 230, 10, -26.8, 0.1, ENDED), (0x21000019, 378, 1, -61.8, 0.1, STOPPED),
        (0x21000019, 379, 51, -26.4, 0.0, ENDED), (0x23000400, 399, 15, -52.8, 0.2, ENDED),
        (0x23000400, 512, 15, -40.6, -0.9, ENDED), (0x23000400, 574, 15, -40.4, -0.1, ENDED),
        (0x21000019, 578, 19, -26.3, 0.1, STOPPED), (0x21000018, 620, 27, -28.8, 0.2, ENDED),
        (0x23000400, 745, 15, -40.7, 0.6, ENDED), (0x2100001b, 788, 16, -30.5, 0.0, ENDED),
        (0x23000400, 791, 15, -40.7, 0.0, ENDED), (0x4000c301, 823, 4, -23.6, 0.0, ENDED),
        (0x4000c300, 836, 10, -26.7, 0.4, ENDED), (0x21000019, 841, 11, -26.2, 0.3, STOPPED),
        (0x23000400, 904, 15, -40.6, -1.1, ENDED), (0x2100001b, 956, 16, -30.5, -0.3, ENDED),
        (0x23000400, 1056, 15, -42.4, -0.3, ENDED), (0x23000400, 1154, 15, -50.7, -4.5, ENDED),
        (0x21000000, 1440, 14, -25.8, 0.0, STOPPED),
    ]),
}


def run(what, **sound):
    turns, other = play(sys.argv[1:], what, 850 if route in BANKS else 1700, NGB_TEST_READ_POLLS="2", NGB_TEST_STREAMS="1", **sound)
    return turns, [line for line in other if line.startswith("Streams")], rows(other, "stream"), rows(other, "bank sound")


def bank_sounds(heard):
    """Return each sound's number, turn, blanks, level, side and end."""
    found = []
    for row in heard:
        # One that ends by itself lasts as long as its samples, and a loop ends when stopped.
        if row["end"] not in (ENDED, STOPPED) or (row["end"] == ENDED) != (row["blanks"] == row["due"]):
            raise SystemExit(f"Never ended\n{row}")
        found.append((int(row["sound"], 0), int(row["turn"]), int(row["blanks"]), float(row["loudest"]),
                      float(row["side"]), row["end"]))
    return found


def check_banks(route, sounds):
    picked, wanted = BANKS[route]
    heard = [sound for sound in sounds if picked(sound[0])]
    first = heard[0][1] if heard else 0
    heard = [(sound, turn - first, *rest) for sound, turn, *rest in heard]

    def close(one, other):
        return one[:3] == other[:3] and one[5] == other[5] and all(
            abs(one[i] - other[i]) < 0.15 for i in (3, 4))
    for one, other in zip(heard, wanted):
        if not close(one, other):
            raise SystemExit(f"Heard {one[0]:#x} {one[1:]}, not {other[0]:#x} {other[1:]}")
    if len(heard) != len(wanted):
        raise SystemExit(f"Heard {len(heard)} of these sounds of the banks, not {len(wanted)}")


route = sys.argv[3]
os.environ.pop("NGB_TEST_SOUND", None)
unheard, read, none, no_banks = run("The run that nobody hears")
heard, read_too, sounded, banks = run("The run with every blank mixed", NGB_TEST_SOUND="1")
if none or no_banks or not sounded or not banks:
    raise SystemExit("The mix was not off in one run and on in the other")
same(unheard, heard, "The mix changed the game")
if not any(" channel " in line for line in read):
    raise SystemExit("The run traced no sounds")
same(read, read_too, "The mix changed what a sound tells the game")
movie = 0
for stream in sounded:
    is_movie = stream["name"].startswith("movie/")
    if is_movie:
        movie = int(stream["asked"])
    # A movie starts with its first picture. A track has to be read first.
    if int(stream["waited"]) > (0 if is_movie else 10):
        raise SystemExit(f"Heard too late\n{stream}")
    if int(stream["still"]) >= int(stream["blanks"]) or not -60 < float(stream["loudest"]) < 0:
        raise SystemExit(f"Not heard\n{stream}")
streams = [stream["name"] for stream in sounded]
if streams != STREAMS[route]:
    raise SystemExit("Other streams sounded\n" + "\n".join(streams))
sounds = bank_sounds(banks)
if route in BANKS:
    check_banks(route, [sound for sound in sounds if sound[1] > movie])
else:
    # A long route has too many to name. They are on both sides.
    sides = [side for *_, level, side, _ in sounds if level > -60]
    if len(sounds) < 500 or min(sides) > -6 or max(sides) < 6:
        raise SystemExit(f"{len(sounds)} sounds of the banks, from {min(sides)} to {max(sides)} dB to the right")
print(f"{len(unheard)} turns were the same with a mix of each blank, and {len(streams)} streams "
      f"and {len(sounds)} sounds of the banks sounded in it")
