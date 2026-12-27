"""The retail layout determines which addresses count as functions."""

import unittest

from config import Range, Symbol, code_ranges, symbols
from image import Placed, function_rows
from progress import count, part
from test_verify import OURS, TABLE, ours, sections


class Progress(unittest.TestCase):
    def setUp(self):
        self.sources = {'src/a.c': [Range('.text', 0x11000, 0x11020)],
                        'sdk/d3d8/b.c': [Range('.text', 0x11020, 0x11040)]}
        self.runs = [(0x11000, 0x11040)]

    def test_retail_classification(self):
        rows = symbols()
        self.assertEqual(len({r.address for r in function_rows(rows, code_ranges())}), 10417)
        self.assertEqual(len({r.address for r in rows}), 16988)

    def test_missing_function_cannot_improve_the_count(self):
        image = ours()
        image.data = b"".join(sections(OURS))
        image.symbols = [s for s in image.symbols if s.address != 0x1020]
        with self.assertRaisesRegex(SystemExit, 'g: missing'):
            count(TABLE, self.sources, self.runs, image)

    def test_folded_aliases_count_once(self):
        rows = TABLE + [Symbol(0x11000, 'alias', '')]
        image = ours(more=[Placed(0x1000, '_alias', True)])
        image.data = b"".join(sections(OURS))
        result = count(rows, self.sources, self.runs, image)
        self.assertEqual(result['The game'][0], 1)
        self.assertEqual(result['Direct3D'], [1, 1, 0])
        self.assertEqual(result['Outside source ranges'], [0, 0, 2])

    def test_assembly_labels_and_mixed_sections(self):
        rows = TABLE + [Symbol(0x11008, 'trans_return_top', ''), Symbol(0x11060, 'table', '')]
        self.assertEqual(function_rows(rows, self.runs), TABLE[:2])
        self.assertEqual(part('sdk/foo/x.c'), 'sdk/foo')
