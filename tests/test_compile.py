"""Check how compiler and linker warnings map back to source files."""

import unittest

from compile import WARNING, diagnostics
from link import source_of


class Compile(unittest.TestCase):
    def test_link_warning_names_the_same_source_in_all_builds(self):
        for directory in ('build', 'build/check', 'build/exact'):
            self.assertEqual(source_of(f'{directory}/obj/src/a.cpp.obj'), 'src/a.cpp')

    def test_a_warning_of_a_file(self):
        found = WARNING.match("src\\a.cpp(52) : warning C4288: nonstandard extension used : 'i'")
        self.assertEqual((found[1], found[2]), ('src\\a.cpp', 'C4288'))

    def test_a_warning_of_the_command_line(self):
        found = WARNING.match("cl : Command line warning D4025 : overriding '/Ob2' with '/Ob1'")
        self.assertEqual((found[1], found[2]), (None, 'D4025'))
        found = WARNING.match('MASM : warning A4018: invalid command-line option : /Ox')
        self.assertEqual((found[1], found[2]), (None, 'A4018'))

    def test_for_scope_warning_notes(self):
        warning = "a.cpp(11) : warning C4288: nonstandard extension used : 'i'"
        used = "        a.cpp(10) : definition of 'i' used"
        ignored = "        a.cpp(5) : definition of 'i' ignored"
        self.assertEqual(list(diagnostics([warning, used, ignored, 'next'])), ['next'])
        self.assertEqual(list(diagnostics([warning, 'other note', used])), ['other note', used])
        self.assertEqual(list(diagnostics([warning.replace('4288', '4100'), used])), [used])

    def test_no_warning(self):
        self.assertIsNone(WARNING.match("src\\a.cpp(52) : error C2065: 'x' : undeclared identifier"))


if __name__ == '__main__':
    unittest.main()
