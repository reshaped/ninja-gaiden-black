"""Check how config.py parses build tables and rejects malformed rows."""

import tempfile
import unittest
from pathlib import Path

from config import code_ranges, disc_ranges, macros, ours, recorded, splits, symbols, warnings


class Config(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)

    def table(self, text):
        """Write the table to a temporary file named after this test."""
        path = Path(self.directory.name) / f'{self.id()}.txt'
        path.write_text(text)
        return path

    def test_symbols(self):
        rows = symbols(self.table('# a comment\n0x00011000 a\n0x00011000 b  # folded\n0x00011010 C::d\n'))
        self.assertEqual([(row.address, row.name) for row in rows], [(0x11000, 'a'), (0x11000, 'b'), (0x11010, 'C::d')])

    def test_symbols_out_of_order(self):
        with self.assertRaises(SystemExit):
            symbols(self.table('0x00011010 a\n0x00011000 b\n'))

    def test_a_name_twice(self):
        with self.assertRaises(SystemExit):
            symbols(self.table('0x00011000 a\n0x00011010 a\n'))

    def test_an_address_written_otherwise(self):
        with self.assertRaises(SystemExit):
            symbols(self.table('0x11000 a\n'))

    def test_the_trees_own(self):
        path = self.table('0x00011000 a\nours D3DDevice_BlockOnFence\nours b_taken\n')
        self.assertEqual([row.name for row in symbols(path)], ['a'])
        self.assertEqual(ours(path), {'D3DDevice_BlockOnFence', 'b_taken'})

    def test_the_trees_own_before_the_games(self):
        with self.assertRaises(SystemExit):
            symbols(self.table('ours b_taken\n0x00011000 a\n'))

    def test_the_trees_own_and_the_games_one_name(self):
        with self.assertRaises(SystemExit):
            ours(self.table('0x00011000 a\nours a\n'))

    def test_a_record(self):
        digest = '0123456789abcdef' * 4
        self.assertEqual(recorded(self.table(f'src/a.c {digest}\n'))['src/a.c'][0], digest)

    def test_a_record_that_breaks_its_rules(self):
        for text in ('src/a.c 0123\n', f'src/a.c {"A" * 64}\n', f'src/a.c {"0" * 64}\nsrc/a.c {"1" * 64}\n'):
            with self.subTest(text=text), self.assertRaises(SystemExit):
                recorded(self.table(text))

    def test_splits(self):
        found = splits(self.table('src/a/b.cpp\n    .text 0x00011000 0x00011010\nsdk/x/y.c\n'))
        self.assertEqual(list(found), ['src/a/b.cpp', 'sdk/x/y.c'])
        self.assertEqual(found['src/a/b.cpp'][0].end, 0x11010)

    def test_ranges_that_overlap(self):
        with self.assertRaises(SystemExit):
            splits(self.table('src/a.c\n    .text 0x00011000 0x00011010\nsrc/b.c\n    .text 0x0001100c 0x00011020\n'))

    def test_a_source_twice(self):
        with self.assertRaises(SystemExit):
            splits(self.table('src/a.c\nsrc/a.c\n'))

    def test_data(self):
        rows = macros(self.table('src/a.c TEXT_1 0x00011000 5\nsrc/a.c NAME 0x00011008 8 wide\nsrc/a.c COUNT 0x0001100c 4 number\n'
                                 'src/b.asm POINTS 0x00011010 32 words\n'))
        self.assertEqual([row.kind for row in rows], ['text', 'wide', 'number', 'words'])

    def test_a_macro_of_another_kind(self):
        with self.assertRaises(SystemExit):
            macros(self.table('src/a.c TEXT_1 0x00011000 5 long\n'))

    def test_a_wide_text_of_odd_length(self):
        with self.assertRaises(SystemExit):
            macros(self.table('src/a.c NAME 0x00011000 5 wide\n'))

    def test_words_that_fill_no_word(self):
        with self.assertRaises(SystemExit):
            macros(self.table('src/a.asm POINTS 0x00011000 6 words\n'))

    def test_macro_lengths(self):
        for spec in ('0', '0 wide', '0 number', '0 words', '3 number', '16 number', '4294967296'):
            with self.subTest(spec=spec), self.assertRaises(SystemExit):
                macros(self.table(f'src/a.c NAME 0x00011000 {spec}\n'))
        for size in (1, 2, 4, 8):
            self.assertEqual(macros(self.table(f'src/a.c NAME 0x00011000 {size} number\n'))[0].length, size)
        with self.assertRaises(SystemExit):
            macros(self.table('src/a.asm POINTS 0x00011001 4 words\n'))

    def test_code_ranges(self):
        first = 'code 0x00011000 0x00011010\n'
        self.assertEqual(code_ranges(self.table(first + 'code 0x00011010 0x00011014\n')),
                         [(0x11000, 0x11010), (0x11010, 0x11014)])
        for text in ('', 'code 0x00011000\n', 'code 0x00011010 0x00011010\n', first + first):
            with self.subTest(text=text), self.assertRaises(SystemExit):
                code_ranges(self.table(text))

    def test_warnings_of_a_file_and_of_its_directory(self):
        table = self.table('src := /GL /O2\nsrc.warnings := C4133\nsrc/a/b.cpp.warnings := C4700\n')
        self.assertEqual(warnings('src/a/b.cpp', table), {'C4700'})
        self.assertEqual(warnings('src/a/c.h', table), {'C4133'})
        self.assertEqual(warnings('sdk/d.c', table), set())

    def test_disc_ranges(self):
        found = disc_ranges(self.table('code 0x00011000 0x00011010\ndata 0x00020000 0x00020008 0x00020004\n'))
        self.assertEqual(found, [(0x20000, 0x20008, (0x20004,))])
        for row in ('0x00020000', '0x00020008 0x00020000', '0x00020000 0x00020006',
                    '0x00020000 0x00020008 0x00020008', '0x00020000 0x00020008 0x00020004 0x00020004'):
            with self.assertRaises(SystemExit):
                disc_ranges(self.table(f'data {row}\n'))


if __name__ == '__main__':
    unittest.main()
