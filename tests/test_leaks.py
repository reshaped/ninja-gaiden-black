"""Numbers and words of a synthetic executable that a source repeats."""

import contextlib
import io
import runpy
import struct
import unittest
from types import SimpleNamespace
from unittest.mock import patch

import leaks

VALUES = 24.625, -310, 7.8125, 5179
WORDS = 'the lantern burns below the seventh stair'


def matches(text, data, allow=()):
    check = leaks.Check()
    check.add('', 'a.cpp', text.encode())
    check.compare(data, lambda offset: 'table')
    return [(found.line, found.last, found.length) for found in check.finish(allow)]


class Leaks(unittest.TestCase):
    def test_a_run_of_numbers_as_written_or_turned_around(self):
        text = 'one\n{24.625F, -310,\n 7.8125F, 5179}\n'
        for order in '<>':
            for sign in (1, -1):
                for code in 'ffff', 'fifi':
                    data = bytes(12) + struct.pack(order + code, *(sign * value for value in VALUES)) + bytes(8)
                    with self.subTest(order=order, sign=sign, code=code):
                        self.assertEqual(matches(text, data), [(2, 3, 4)])
        halves = struct.pack('<5h', 0, 1234, -4321, 777, 2468)
        self.assertEqual(matches('1234, -4321, 777, 2468', halves + bytes(6)), [(1, 1, 4)])

    def test_a_table_of_fractions(self):
        values = 0.625, -0.3125, 0.8203125, 0.140625
        self.assertEqual(matches(', '.join(map(str, values)), struct.pack('<4f', *values)), [(1, 1, 4)])

    def test_eight_digits_are_an_address_only_in_the_build_tables(self):
        values = 0x00a3f719, 0x005e2c4d, 0x00b71e93, 0x0017d86b
        text = ', '.join(f'0x{value:08x}' for value in values)
        for path, found in ('a.cpp', 1), ('config/data.txt', 0):
            check = leaks.Check()
            check.add('', path, text.encode())
            check.compare(struct.pack('<4I', *values), lambda offset: 'table')
            self.assertEqual(len(check.finish(())), found, path)

    def test_a_row_allows_no_longer_match(self):
        data = struct.pack('<4f', *VALUES)
        for most, found in (4, []), (3, [(1, 1, 4)]):
            self.assertEqual(matches(', '.join(map(str, VALUES)), data, [('a.*', 'tab*', most)]), found)

    def test_a_binary_file_under_any_name(self):
        for data in b'text\0', b'\xff\xd8\xff', b'GIF89a':
            check = leaks.Check()
            check.add('abc', 'notes.txt', data)
            self.assertEqual([leaks.shown(found) for found in check.finish([('*', '*.afs', 99)])],
                             [f'abc:notes.txt:1: {len(data)} bytes of binary content'])

    def test_what_is_common_is_no_match(self):
        self.assertEqual(matches('24.625, 7.8125', struct.pack('<4f', 24.625, 7.8125, 0, 0)), [])
        for values in range(0, 1536, 256), range(1300, 13000, 1300), (11, 21, 35, 47):
            self.assertEqual(matches(', '.join(map(str, values)), struct.pack(f'<{len(values)}I', *values) + bytes(8)), [])
        self.assertEqual(matches('24.625, -310, 7.8125, 5179', bytes(64)), [])

    def test_six_words_in_a_row(self):
        for data in WORDS.encode(), WORDS.encode('utf-16-le'):
            for text in '// The lantern burns\n// below the seventh stair.', '"The lantern burns\\n"\n"\\tbelow the seventh stair"':
                self.assertEqual(matches(f'// a\n{text}', data + bytes(8)), [(2, 3, 6)])
        for text in 'the lantern burns', 'at the end of the day':
            self.assertEqual(matches(text, f'{WORDS} at the end of the day'.encode()), [])

    def test_a_report_has_no_value(self):
        self.assertEqual(leaks.shown(leaks.Found('a.cpp', 2, 3, 4, 'numbers of 32 bits', 'table', 'abc')),
                         'abc:a.cpp:2-3: 4 numbers of 32 bits, as in table')

    def test_a_match_stops_the_command(self):
        executable = SimpleNamespace(data=struct.pack('<4f', *VALUES), place=lambda offset: 'table')
        for text, stops in (', '.join(map(str, VALUES)), True), ('24.625', False):
            said = io.StringIO()
            with self.subTest(stops=stops), patch('leaks.original', return_value='default.xbe'), \
                    patch('leaks.Executable', return_value=executable), patch('leaks.permitted', return_value=[]), \
                    patch('leaks.staged', return_value=[('', 'a.cpp', f'one\n{text}'.encode())]), \
                    patch('sys.argv', ['leaks.py']), contextlib.redirect_stdout(said):
                if not stops:
                    leaks.main()
                    self.assertIn('no match', said.getvalue())
                    continue
                with self.assertRaises(SystemExit) as stopped:
                    leaks.main()
                self.assertIn('a.cpp:2: 4 numbers of 32 bits, as in table', str(stopped.exception))
                self.assertNotRegex(str(stopped.exception), '24.625|310|7.8125|5179')
                self.assertNotIn('no match', said.getvalue())

    def test_no_disc_is_no_failure(self):
        said = io.StringIO()
        with patch('leaks.original', return_value=None), patch('sys.argv', ['leaks.py']), \
                contextlib.redirect_stdout(said):
            leaks.main()
        self.assertIn('skipped', said.getvalue())

    def test_an_old_python_is_named(self):
        with patch('sys.version_info', (3, 10, 12)), self.assertRaises(SystemExit) as stopped:
            runpy.run_path(leaks.__file__)
        self.assertIn('Python 3.11', str(stopped.exception))


if __name__ == '__main__':
    unittest.main()
