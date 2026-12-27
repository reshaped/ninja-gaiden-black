"""Check how wibo.py resolves paths printed by Windows programs."""

import os
import tempfile
import unittest
from pathlib import Path

from wibo import local


class Local(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        # Use capitals in the checkout path and put one header outside it.
        self.outside = Path(scratch.name).resolve() / 'Work'
        self.tree = self.outside / 'Tree'
        (self.tree / 'src').mkdir(parents=True)
        (self.tree / 'src/a.cpp').write_text('')
        (self.outside / 'B.h').write_text('')
        self.addCleanup(os.chdir, os.getcwd())
        os.chdir(self.tree)

    def test_a_path_as_it_was_given(self):
        self.assertEqual(local('src\\a.cpp'), 'src/a.cpp')

    def test_a_whole_path_in_lower_case(self):
        # Simulate a code generator warning with a lowercase path.
        printed = 'z:' + str(self.tree / 'src/a.cpp').lower().replace('/', '\\')
        self.assertEqual(local(printed), 'src/a.cpp')

    def test_a_path_outside_here(self):
        printed = 'z:' + str(self.outside / 'B.h').lower().replace('/', '\\')
        self.assertEqual(local(printed), str(self.outside / 'B.h'))


if __name__ == '__main__':
    unittest.main()
