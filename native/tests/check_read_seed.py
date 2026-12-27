"""Run a route with the same seed twice and with another once, and compare every turn."""

import sys

from traces import same, trace


def run(seed):
    return trace(sys.argv[1:], f"Seed {seed}", 280, NGB_TEST_READ_POLLS="6",
                 NGB_TEST_READ_SEED=seed)


first, again, other = run("1"), run("1"), run("2")
same(first, again, "Seed 1 did not repeat")
if first == other:
    raise SystemExit("Seeds 1 and 2 gave the same trace")
print(f"Seed 1 repeated {len(first)} turns. Seed 2 took {len(other)} and differed")
