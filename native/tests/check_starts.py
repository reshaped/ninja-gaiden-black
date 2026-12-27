"""Run the actual start selector with a tiny listing and simulated game reports."""

import contextlib
import io
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

RUNNER = Path(__file__).with_name("synthetic_starts.py")
CHECK = ("--map", "2", "--map", "27", "--check", "--kind", "default")


class Starts(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.called = []
        self.timeout = False

    def game(self, command, **kwargs):
        if command[2] == "--synthetic-starts":
            rows = "map\t2\nmap\t27\nstart\tdefault\t1\t2\t9\t0\n"
            if command[3] == "0":
                rows += "start\tdefault\t1\t27\t5\t0\n"
            return subprocess.CompletedProcess(command, 0, rows)
        _, _, _, difficulty, _, number, stage, _ = command
        self.called.append((difficulty, number))
        out = kwargs["stdout"]
        if self.timeout:
            self.timeout = False
            print("timed out", file=out)
            raise subprocess.TimeoutExpired(command, 1)
        print("handover", stage, stage, stage, 0, 0, sep="\t", file=out)
        print("draws\tstrips 3 mirror strips", int(number == "2"), file=out)
        for kind in ("stage handler", "piece kind", "unit", "player's stage", "stage in use", "event"):
            print("ran", kind, stage, sep="\t", file=out)
        print("ended\twhole pattern\t5\t5\t2\t5\t1", file=out)
        return subprocess.CompletedProcess(command, 0)

    def sweep(self, *args, folder="run"):
        argv = [str(RUNNER), "game", "disc", "--jobs", "1", "--out", str(self.folder / folder), *args]
        output = io.StringIO()
        with patch.object(sys, "argv", argv), patch.object(subprocess, "run", self.game):
            with contextlib.redirect_stdout(output):
                runpy.run_path(str(RUNNER), run_name="__main__")
        return output.getvalue()

    def test_required_map(self):
        with self.assertRaisesRegex(SystemExit, r"Missing required.*\(1, 27\)"):
            self.sweep(*CHECK, "--difficulty", "0", "--difficulty", "1", "--drew", "mirror strips")
        self.assertFalse(self.called)
        self.sweep("--map", "2", "--map", "27")
        self.assertEqual(self.called, [("1", "2")])

    def test_named_and_draw(self):
        with self.assertRaisesRegex(SystemExit, "Missing named starts"):
            self.sweep("--start", "1-1-27-5-0", "--start", "1-1-2-9-0")
        with self.assertRaisesRegex(SystemExit, "No mirror strips on map 27"):
            self.sweep(*CHECK, "--difficulty", "0", "--drew-on", "27", "mirror strips")
        self.sweep(*CHECK, "--difficulty", "0", "--drew-on", "2", "mirror strips")

    def test_baseline(self):
        self.sweep(*CHECK, "--difficulty", "0", folder="base")
        compare = ("--same-as", str(self.folder / "base/starts.tsv"), "--difficulty", "0", "--map", "2")
        with self.assertRaisesRegex(SystemExit, "Missing start"):
            self.sweep(*compare)
        self.sweep(*compare, "--subset")

    def test_timeout(self):
        self.timeout = True
        self.assertIn("Completed after a timeout: 1", self.sweep("--map", "2", "--check"))
        self.assertEqual(next((self.folder / "run").glob("*.timeout.out")).read_text(), "timed out\n")


if __name__ == "__main__":
    unittest.main()
