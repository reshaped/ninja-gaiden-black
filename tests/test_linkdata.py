"""COFF objects and linker records that the link takes as inputs."""

import struct
import tempfile
import unittest
from pathlib import Path

import coff
from image import coded
from linkdata import imports, kernel_exports, stub, table
from xbe import Section, Xbe


def relocations(obj, section):
    names = {s.index: s.name for group in obj.symbols.values() for s in group}
    return [(at, names[index], kind) for at, index, kind in struct.iter_unpack(
        '<IIH', obj.data[section.relocations:section.relocations + 10 * section.count])]


class Objects(unittest.TestCase):
    def test_relocations_and_aliases_round_trip(self):
        writer = coff.Writer()
        writer.add('.text$00011000', 0x60100020, b'\xe8' + bytes(4) + b'\xa1' + bytes(4),
                   [('_first', 0, True, True), ('_alias', 0, True, True), ('_$E1', 5, True, False)],
                   [(1, '_another_function', coff.REL32), (6, '_table', coff.DIR32)])
        writer.add('.data$00420000', 0xc0100040, b'abcd', [('_table', 0, False, True)])
        obj = coff.Object('example.obj', writer.write())
        self.assertEqual(obj.sections[1].name, '.text$00011000')
        self.assertEqual([s.name for s in obj.symbols[0]], ['_another_function'])
        self.assertEqual([(s.name, s.value, s.storage) for s in obj.symbols[1]],
                         [('_first', 0, coff.EXTERNAL), ('_alias', 0, coff.EXTERNAL), ('_$E1', 5, coff.STATIC)])
        self.assertEqual(relocations(obj, obj.sections[1]),
                         [(1, '_another_function', coff.REL32), (6, '_table', coff.DIR32)])

    def test_duplicate_public_and_split_field_fail(self):
        writer = coff.Writer()
        with self.assertRaisesRegex(SystemExit, 'invalid relocation'):
            writer.add('.data', 0, bytes(4), fields=[(1, '_x', coff.DIR32)])
        writer.add('.data', 0, bytes(8), [('_x', 0, False, True), ('_x', 4, False, True)])
        with self.assertRaisesRegex(SystemExit, 'duplicate public'):
            writer.write()

    def test_import_order_and_directory_relocations(self):
        writer = coff.Writer()
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'kernel.def'
            path.write_text('EXPORTS\n  One@4 @1 NONAME\n  @Two@4 @12 NONAME\n')
            imports(writer, kernel_exports(path), ['__imp_@Two@4', '__imp__One@4'])
            with self.assertRaisesRegex(SystemExit, 'unknown kernel import'):
                imports(coff.Writer(), kernel_exports(path), ['__imp__Missing'])
        obj = coff.Object('imports.obj', writer.write())
        sections = {s.name: s for s in obj.sections.values()}
        for key in ('.idata$4', '.idata$5'):
            self.assertEqual(struct.unpack_from('<3I', obj.data, sections[key].offset), (0x8000000c, 0x80000001, 0))
        directory = relocations(obj, sections['.idata$2'])
        self.assertEqual([(f, k) for f, _, k in directory], [(0, 7), (12, 7), (16, 7)])
        self.assertEqual(directory[-1][1], '__imp_@Two@4')

    def test_supplemental_data_comes_from_the_games_stored_data(self):
        game = Xbe.__new__(Xbe)
        game.data = bytearray(b'codeword')
        game.sections = [Section('.text', 0x11000, 4, 0, 4, 0), Section('.rdata', 0x3e9000, 8, 4, 4, 0)]
        self.assertEqual(table(game, 0x3e9000, 0x3e9004), b'word')
        for start, why in ((0x11000, 'whole words'), (0x3e9004, 'past the stored data'), (0x500000, 'whole words')):
            with self.assertRaisesRegex(SystemExit, why):
                table(game, start, start + 4)

    def test_the_dos_stub_has_the_size_asked_for(self):
        data = stub(0xc0)
        self.assertEqual((len(data), bytes(data[:2])), (0xc0, b'MZ'))
        self.assertEqual(struct.unpack_from('<H', data, 2), (0xc0,))

    def test_only_a_section_and_its_suffixes_are_code(self):
        self.assertTrue(coded('XPP$003d97c0', 'XPP', 'CODE'))
        self.assertTrue(coded('XPP', 'XPP', 'CODE'))
        self.assertFalse(coded('XPPX', 'XPP', 'CODE'))
        self.assertFalse(coded('XPP$003d97c0', 'XPP', 'DATA'))


if __name__ == '__main__':
    unittest.main()
