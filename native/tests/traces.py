"""Trace every turn of a source_disc run."""

import os
import subprocess
import time

began = time.monotonic()


def finish(command, what, limit, **environment):
    """Run a command to its end, up to a limit in seconds since the script began.

    Keep the limit below CTest's own. When CTest kills the script, nobody sees
    what the command had printed.
    """
    try:
        return subprocess.run(
            command, capture_output=True, text=True, errors="replace",
            env={**os.environ, **environment},
            timeout=max(1, began + limit - time.monotonic()))
    except subprocess.TimeoutExpired as late:
        # These are bytes, whatever the text option says.
        said = [(part or b"")[-3000:].decode(errors="replace")
                for part in (late.stdout, late.stderr)]
        raise SystemExit(f"{what} still ran after {limit} seconds\n" +
                         "\n".join(said)) from None


def play(command, what, limit, **environment):
    """Return what the run prints as it goes: a line for each turn, and the rest."""
    run = finish(command, what, limit, NGB_TEST_TRACE="1", **environment)
    turns, other = [], []
    for line in run.stderr.splitlines():
        (turns if line.startswith("Trace ") else other).append(line)
    if run.returncode or not turns:
        raise SystemExit(f"{what} exited with {run.returncode} after "
                         f"{len(turns)} turns\n" + "\n".join(other[-30:]))
    return turns, other


def rows(lines, kind):
    """Return the rows of one kind that a run printed, each as a dictionary.

    A row is its kind and then its fields, name=value, with tabs between them.
    """
    return [dict(field.split("=", 1) for field in line.split("\t")[1:])
            for line in lines if line.startswith(f"{kind}\t")]


def trace(command, what, limit, **environment):
    return play(command, what, limit, **environment)[0]


def same(first, second, what):
    for turn, (a, b) in enumerate(zip(first, second), 1):
        if a != b:
            raise SystemExit(f"{what} at turn {turn}\n{a}\n{b}")
    if len(first) != len(second):
        raise SystemExit(f"{what} after {min(len(first), len(second))} turns, "
                         f"where one run ended")
