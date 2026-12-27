"""Bounds of the stored and loaded parts of an Xbox executable and of the linked PE."""

import struct
import unittest
from unittest.mock import patch

from image import Image
from xbe import BASE, MAGIC, SECTIONS, Xbe


def image():
    data = bytearray(0x200)
    data[:4] = MAGIC
    struct.pack_into('<4I', data, BASE, 0x10000, 0x200, 0x2000, 0x184)
    struct.pack_into('<II', data, SECTIONS, 1, 0x10184)
    struct.pack_into('<6I', data, 0x184, 0, 0x11000, 8, 0x200, 4, 0x101bc)
    data[0x1bc:0x1c1] = b'.data'
    return data + b'test'


def load(data):
    with patch('xbe.content', return_value=data):
        return Xbe('example.xbe')


def linked(held=b'test'):
    """A PE header with one section of eight bytes that stores the first four."""
    data = bytearray(248 + 40)
    data[:4] = b'PE\0\0'
    struct.pack_into('<H', data, 6, 1)
    struct.pack_into('<H', data, 20, 224)
    struct.pack_into('<I', data, 52, 0x10000)
    data[248:253] = b'.data'
    struct.pack_into('<4I', data, 256, 8, 0x1000, 4, len(data))
    files = {'a.exe': bytes(data) + held, 'a.map': b' 0001:00000000       _a                         00011000     a.obj\n'}
    with patch('image.content', side_effect=files.get):
        return Image('a.exe', 'a.map')


class Linked(unittest.TestCase):
    def test_zero_fill_begins_after_the_last_stored_byte(self):
        image = linked()
        self.assertEqual(image.read(0x11002, 6), b'st' + bytes(4))
        self.assertEqual(image.read(0x11005, 3), bytes(3))
        self.assertIsNone(image.read(0x11004, 5))

    def test_truncated_storage_is_not_zero_fill(self):
        with self.assertRaisesRegex(SystemExit, 'past the file end'):
            linked(b'tes')
        image = linked()
        image.data = image.data[:-1]
        self.assertIsNone(image.read(0x11000, 8))
        self.assertEqual(image.read(0x11000, 3), b'tes')


class Executable(unittest.TestCase):
    def test_zero_fill_begins_after_the_last_stored_byte(self):
        game = load(image())
        self.assertEqual(game.sections[0].name, '.data')
        self.assertEqual(game.read(0x11002, 6), b'st' + bytes(4))
        self.assertEqual(game.read(0x11005, 3), bytes(3))
        self.assertIsNone(game.read(0x11004, 5))
        self.assertIsNone(game.read(0x11004, -1))

    def test_truncated_storage_is_not_zero_fill(self):
        data = image()
        for end in (4, 0x180, 0x200, 0x203):
            with self.subTest(end=end), self.assertRaises(SystemExit):
                load(data[:end])
        game = load(data)
        game.data = data[:-1]
        self.assertIsNone(game.read(0x11000, 8))

    def test_bad_section_and_name_offsets(self):
        for field, value in ((SECTIONS, 2**32 - 1), (SECTIONS + 4, 0xffff), (SECTIONS + 4, 0x101fc),
                             (0x188, 0x11ffc), (0x190, 0x1ff), (0x194, 9), (0x198, 0xffff), (0x198, 0x10200)):
            data = image()
            struct.pack_into('<I', data, field, value)
            with self.subTest(field=field, value=value), self.assertRaises(SystemExit):
                load(data)

    def test_name_must_end_in_headers(self):
        data = image()
        data[0x1bc:0x200] = b'x' * (0x200 - 0x1bc)
        data[0x200] = 0
        with self.assertRaisesRegex(SystemExit, 'unterminated name'):
            load(data)


if __name__ == '__main__':
    unittest.main()
