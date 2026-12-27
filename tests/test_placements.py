"""Locate unnamed blocks from layout.txt by following pointers."""

import struct
import unittest

from image import Image
from placements import Span, found
from things import Built, Things
from xbe import Section, Xbe


def loaded(start, data):
    """Load the data in a single section at the given address."""
    xbe = Xbe.__new__(Xbe)
    xbe.data, xbe.sections = data, [Section('.data', start, len(data), 0, len(data), 0)]
    return xbe


class Blocks(unittest.TestCase):
    # The build loads at 0x2000 and the game at 0x5000. Both start with
    # a three-word table. The two blocks after it swap places in the build.
    def found(self, ours, game, blocks, listed=None):
        things = Things.__new__(Things)
        things.image = Image.__new__(Image)
        things.image.fields = {0x2000 + 4 * n: True for n, word in enumerate(ours) if word}
        things.image.field_list = sorted(things.image.fields)
        things.built = Built(loaded(0x2000, struct.pack(f'<{len(ours)}I', *ours)), 0)
        original = loaded(0x5000, struct.pack(f'<{len(game)}I', *game))
        return found(things, [Span(0x2000, 0x5000, 12)], blocks, listed or {}, original)

    def test_a_block_is_found_through_another(self):
        # The table points to the first block, which points to the second.
        ours = [0x2010, 0, 0, 0, 0x200c]
        game = [0x500c, 0, 0, 0x5010, 0]
        self.assertEqual(self.found(ours, game, {0x500c: 4, 0x5010: 4}), {0x500c: 0x2010, 0x5010: 0x200c})

    def test_a_reference_inside_a_block(self):
        self.assertEqual(self.found([0x2012, 0, 0, 0, 0], [0x500e, 0, 0, 0, 0], {0x500c: 4}), {0x500c: 0x2010})

    def test_one_past_a_named_table_is_not_the_block_after_it(self):
        # The second word points one past the table in both images. In the game, a block
        # starts at that same address.
        ours, game = [0x2010, 0x200c, 0, 0, 0], [0x500c, 0x500c, 0, 0, 0]
        with self.assertRaisesRegex(SystemExit, 'our build has it at'):
            self.found(ours, game, {0x500c: 4})
        self.assertEqual(self.found(ours, game, {0x500c: 4}, {0x2004: ('_table', 12)}), {0x500c: 0x2010})

    def test_a_block_nothing_refers_to_is_left_out(self):
        self.assertEqual(self.found([0, 0, 0, 0, 0], [0, 0, 0, 0, 0], {0x500c: 4}), {})


if __name__ == '__main__':
    unittest.main()
