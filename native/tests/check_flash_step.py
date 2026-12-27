"""Play one route twice, and compare every turn and every sample of the game's own sound.

check_flash_step.py source_disc disc --flash-step-unused profile
    Flash Step is off, and then on without being used.
check_flash_step.py source_disc disc --flash-step-fight profile
    It is used with its sound, and then without it.
"""

import sys

from traces import play, rows, same


def run(what, on, **settings):
    turns, other = play(sys.argv[1:], what, 850, NGB_TEST_READ_POLLS="2", NGB_TEST_SOUND="1",
                        NGB_TEST_FLASH_STEP=str(int(on)), **settings)
    if any(line.startswith("Flash Step is on") for line in other) != on:
        raise SystemExit(f"{what} did not follow the option")
    [mix] = rows(other, "mix")
    return turns, mix["own"], int(mix["added"])


if sys.argv[3] == "--flash-step-unused":
    first, own, added = run("The run without Flash Step", False)
    second, own_again, added_again = run("The run with Flash Step", True)
    what, wanted = "Flash Step", False
    said = "with Flash Step on and unused"
else:
    first, own, added = run("The run without its sounds", True, NGB_TEST_NO_ADDED_SOUND="1")
    second, own_again, added_again = run("The run with its sounds", True)
    what, wanted = "The sounds of Flash Step", True
    said = f"beside {added_again} samples of Flash Step"
same(first, second, f"{what} changed the game")
if own != own_again:
    raise SystemExit(f"{what} changed the game's own sound")
if added or bool(added_again) != wanted:
    raise SystemExit(f"The port added {added} and {added_again} samples")
print(f"{len(first)} turns and all of the game's own sound were the same {said}")
