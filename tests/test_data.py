"""Check initializers generated from game data and placeholders for the stub build."""

import struct
import unittest
from unittest.mock import patch

from codeview import DATA_MEMBER, FIELD_LIST, Array, Debug, Member, Record, Scalar
from config import Macro, Symbol
from data import Writer, assembly_text, assembly_words, float_text, included, placeholder, quoted, reader, scalar_at, stub, \
    wide_quoted
from xbe import EXECUTABLE, Section, Xbe

INT = Scalar(4, 'signed', 'int')
FLOAT = Scalar(4, 'float', 'float')
POINT = Record(8, 'struct Point', [Member(0, 'x', INT), Member(4, 'y', FLOAT)], False)


class Imports(unittest.TestCase):
    def setUp(self):
        self.game = Xbe.__new__(Xbe)
        self.game.data = b'datacode'
        self.game.sections = [Section('MIXED', 0x1000, 12, 0, 8, EXECUTABLE)]

    def test_data_can_share_a_section_with_code(self):
        with patch('data.code_ranges', return_value=[(0x1004, 0x1008)]):
            read = reader('src/test.cpp', self.game, [])
        self.assertEqual(read(0x1000, 4, 'datum'), b'data')
        for address, size in ((0x1000, 5), (0x1004, 1), (0x1000, 12)):
            with self.subTest(address=address, size=size), self.assertRaisesRegex(SystemExit, 'overlaps code'):
                read(address, size, 'datum')

    def test_imports_end_at_the_next_symbol_or_the_last_stored_byte(self):
        read = reader('src/test.cpp', self.game, [Symbol(0x1004, 'next', '')])
        self.assertEqual(read(0x1004, 4, 'next'), b'code')
        with self.assertRaisesRegex(SystemExit, 'next symbol'):
            read(0x1000, 5, 'datum')
        for address, size in ((0x1004, 5), (0x1008, 4)):
            with self.subTest(address=address), self.assertRaisesRegex(SystemExit, 'stored bytes'):
                read(address, size, 'next')
        with self.assertRaisesRegex(SystemExit, 'one linked section'):
            read(0x1008, 5, 'datum')

    def test_only_the_encoder_command_buffer_has_a_zero_filled_tail(self):
        self.game.data = b'x' * 76
        self.game.sections = [Section('DOLBY', 0x1000, 96, 0, 76, 0)]
        read = reader('sdk/dsound/ep_dsp.cpp', self.game, [])
        self.assertEqual(read(0x1000, 96, 'ep_commands'), self.game.data + bytes(20))
        with self.assertRaisesRegex(SystemExit, 'stored bytes'):
            read(0x1000, 96, 'other')
        with self.assertRaisesRegex(SystemExit, 'stored bytes'):
            read(0x1000, 92, 'ep_commands')


class Data(unittest.TestCase):
    def test_a_float_reads_back_as_its_bits(self):
        for value in (0.1, 1.0 / 3, -0.0, 3.4028234663852886e38, 1e-45):
            held = struct.pack('<f', value)
            self.assertEqual(struct.pack('<f', float(float_text(held)[:-1])), held)

    def test_a_refused_value_is_not_printed(self):
        writer = Writer(True, {})
        flag, padded = Scalar(1, 'bool', 'bool'), Record(8, 'struct Padded', [Member(0, 'x', INT)], False)
        for refuse, kind, held in ((writer.scalar, Scalar(4, 'pointer', 'int *'), b'\x5a' * 4),
                                   (writer.scalar, FLOAT, b'\x5a\x5a\xff\xff'), (writer.scalar, flag, b'\x5a'),
                                   (writer.padding, padded, b'\x5a' * 8)):
            with self.subTest(size=kind.size, held=len(held)):
                with self.assertRaises(SystemExit) as refused:
                    refuse(kind, held, 'datum')
                self.assertNotRegex(str(refused.exception), '(?i)5a|90')

    def test_a_float_that_is_no_number(self):
        self.assertIsNone(float_text(struct.pack('<I', 0x7fc00000)))

    def test_a_string_escapes_what_isnt_plain(self):
        self.assertEqual(quoted(b'a"\\?\n'), '"a\\"\\\\\\077\\012"')

    def test_a_wide_string_splits_after_a_hex_escape(self):
        self.assertEqual(wide_quoted(struct.pack('<3H', 0x3042, ord('1'), ord('a'))), 'L"\\x3042" L"1a"')

    def test_placeholders_of_one_length_differ(self):
        written = {placeholder(index, 3, False) for index in range(1, 600)}
        self.assertEqual(len(written), 599)
        self.assertTrue(all(len(text) == 3 and b'\0' not in text for text in written))

    def test_a_struct_and_its_members(self):
        writer = Writer(True, {})
        held = struct.pack('<if', -2, 0.5)
        self.assertEqual(writer.initializer(POINT, held, 'p', top=True), '-2, 0.5f')
        self.assertEqual(writer.initializer(Array(16, POINT), held * 2, 'p', top=True),
                         '{ -2, 0.5f },\n{ -2, 0.5f }')

    def test_a_pointer_by_its_name(self):
        writer = Writer(True, {0x1000: 'table'})
        pointer = Scalar(4, 'pointer', 'Point *')
        self.assertEqual(writer.scalar(pointer, struct.pack('<I', 0x1000), 'p'), '(Point *)&table')
        self.assertEqual(writer.scalar(pointer, bytes(4), 'p'), '0')
        with self.assertRaises(SystemExit):
            writer.scalar(pointer, struct.pack('<I', 0x1004), 'p')

    def test_an_assembly_sources_text(self):
        self.assertEqual(assembly_text('T_TEXT', b'a"b\x8c' + b'c' * 13),
                         '        public  T_TEXT\n'
                         'T_TEXT                  db      "a", 022h, "b", 08ch, "cccccccccccc"\n'
                         '                        db      "c", 000h\n')

    def test_an_assembly_sources_words(self):
        self.assertEqual(assembly_words('POINTS', struct.pack('<5I', 0x3f800000, 1, 2, 3, 0xbf89999a)),
                         'POINTS macro\n'
                         '        dd      03f800000h, 000000001h, 000000002h, 000000003h\n'
                         '        dd      0bf89999ah\n'
                         'endm\n')

    def test_an_assembly_source_takes_texts_and_words(self):
        source = 'src/a.asm'
        text = '        include a/values.inc\n        include a/text.inc   ; the texts\n'
        rows = [Macro(source, 'T_TEXT', 0x1000, 2, 'text', ''), Macro(source, 'W', 0x2000, 4, 'words', '')]
        self.assertEqual(stub(source, text, rows), {'text.inc': assembly_text('T_TEXT', placeholder(1, 2, False)),
                                                     'values.inc': assembly_words('W', bytes(4))})
        # Numbers take their type from a C or C++ initializer. Only assembly sources can
        # import raw words.
        with self.assertRaises(SystemExit):
            stub(source, text, [Macro(source, 'N', 0x1000, 4, 'number', '')])
        with self.assertRaises(SystemExit):
            stub('src/a.c', '#include "a/values.inc"\n', [Macro('src/a.c', 'W', 0x2000, 4, 'words', '')])

    def test_an_assembly_source_takes_no_body(self):
        with self.assertRaises(SystemExit):
            included('src/a.asm', '        include a/points.inc\n')

    def test_padding_the_game_holds_otherwise(self):
        padded = Record(8, 'struct Pair', [Member(0, 'a', Scalar(1, 'char', 'char')), Member(4, 'b', INT)], False)
        writer = Writer(False, {})
        writer.padding(padded, b'\1\0\0\0\2\0\0\0', 'p')
        with self.assertRaises(SystemExit):
            writer.padding(padded, b'\1\0\7\0\2\0\0\0', 'p')

    def test_bits_of_a_unit_no_field_takes(self):
        # The initializer writes only the declared bits, so any other set bit would be lost.
        byte = Scalar(1, 'unsigned', 'unsigned char')
        flags = Record(1, 'struct Flags', [Member(0, 'on', byte, 0, 1), Member(0, 'kind', byte, 4, 3)], False)
        writer = Writer(True, {})
        writer.padding(flags, b'\x71', 'p')
        self.assertEqual(writer.initializer(flags, b'\x71', 'p', top=True), '1, 7')
        for held in (b'\x80', b'\x02'):
            with self.subTest(held=held), self.assertRaisesRegex(SystemExit, 'padding at \\+0x0'):
                writer.padding(flags, held, 'p')
        wide = Record(4, 'struct Wide', [Member(0, 'low', INT, 0, 9)], False)
        writer.padding(wide, b'\xff\x01\0\0', 'p')
        with self.assertRaisesRegex(SystemExit, 'padding at \\+0x1'):
            writer.padding(wide, b'\xff\x03\0\0', 'p')

    def test_a_number_by_its_place(self):
        self.assertIs(scalar_at(Array(16, POINT), 12, 4), FLOAT)
        self.assertIsNone(scalar_at(Array(16, POINT), 10, 4))


class Types(unittest.TestCase):
    def fields(self, body):
        debug = Debug.__new__(Debug)
        debug.path, debug.records = 'a.obj', {0x1000: (FIELD_LIST, body)}
        return [kind for kind, _, _ in debug.fields(0x1000)]

    def test_padding_moves_to_the_next_field(self):
        member = struct.pack('<HHIH', DATA_MEMBER, 3, 0x74, 0) + b'x\0'
        self.assertEqual(self.fields(member + b'\xf2\xf1' + member), [DATA_MEMBER, DATA_MEMBER])

    def test_padding_that_stays_or_leaves_the_list(self):
        # A count of zero would read the same byte forever.
        for body in (b'\xf0\0\0\0', b'\xf3\xf2'):
            with self.subTest(body=body), self.assertRaisesRegex(SystemExit, 'invalid padding'):
                self.fields(body)


if __name__ == '__main__':
    unittest.main()
