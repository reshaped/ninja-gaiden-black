"""Exercise the original game helpers without the Xbox toolchain or a disc."""

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


class Game(unittest.TestCase):
    @unittest.skipUnless(shutil.which('c++'), 'host C++ compiler unavailable')
    def test_game_helpers(self):
        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / 'game'
            subprocess.run(['c++', '-std=c++17', '-O2', '-Isrc', 'tests/game.cpp',
                            'src/math/angle_sectors.cpp', 'src/math/ease.cpp', 'src/math/sort.cpp',
                            'src/ui/number.cpp', 'src/render/color.cpp', 'src/render/color_unit.cpp',
                            'src/render/color_blend.cpp', '-o', binary], check=True)
            subprocess.run([binary], cwd=directory, check=True)


if __name__ == '__main__':
    unittest.main()
