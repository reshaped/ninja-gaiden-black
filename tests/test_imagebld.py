"""Check the XBE library table, thread-local data and shared section pages."""

import contextlib
import io
import struct
import unittest
from pathlib import Path
from unittest.mock import patch

from image import Image, Placed
from executable import Part, counted, flags
from xbe import HEAD_READ_ONLY, TAIL_READ_ONLY, WRITABLE
from imagebld import codeview, fact, library, settings, thread_data


def image(symbols):
    """Build an image with the supplied (address, symbol) pairs in its map."""
    found = Image.__new__(Image)
    found.symbols = [Placed(address, symbol, True) for address, symbol in symbols]
    return found


class ImageBuilder(unittest.TestCase):
    def test_fact_must_fit_in_the_file(self):
        self.assertEqual(fact(b'ABCDE', {'offset': 1, 'size': 4}, 'test'), b'BCDE')
        with self.assertRaisesRegex(SystemExit, 'file end'):
            fact(b'ABCDE', {'offset': 3, 'size': 4}, 'test')

    def test_stub_validates_offsets_and_field_widths(self):
        self.assertEqual(fact(None, {'offset': 0, 'size': 4}, 'pe.time'), bytes(4))
        for offset, size in ((-1, 4), (False, 4), ('1', 4), (0, 0), (0, True), (0, -1), (0xffffffff, 2)):
            with self.subTest(offset=offset, size=size), self.assertRaises(SystemExit):
                fact(None, {'offset': offset, 'size': size}, 'test')
        for field in ('pe.time', 'image.time', 'certificate.title', 'image.debug_name', 'pe.pdb_id'):
            with self.subTest(field=field), self.assertRaises(SystemExit):
                fact(None, {'offset': 0, 'size': 3}, field)

    def test_inserted_files_require_complete_payloads(self):
        manifest = Path('config/xbe.toml').read_bytes()
        extra = b'\n[[inserted]]\nname = {offset = 0, size = 1}\noffset = 0x800000\nsize = 8\n'
        with patch('imagebld.content', return_value=manifest + extra):
            with self.assertRaisesRegex(SystemExit, 'inserted file .*file end'):
                settings(bytes(0x800004))

    def test_library_fields_must_fit_their_slots(self):
        manifest = Path('config/xbe.toml').read_bytes()
        for name, qfe in (('TOOLONG99', 0), ('VALID', 8192)):
            library = f'\n[[library]]\nname = "{name}"\nbuild = 1\nqfe = {qfe}\napproved = 0\n'
            with self.subTest(name=name), patch('imagebld.content', return_value=manifest + library.encode()):
                with self.assertRaisesRegex(SystemExit, 'library'):
                    settings()

    def test_each_function_at_its_address_moved(self):
        held = bytearray(struct.pack('<6I', 1, 2, 7, 0x11000, 8, 0x11020))
        library(held, image([(0x1000, '_f@4'), (0x1020, '?g@n@@YAXXZ')]), 0x400, {0x11000: 'f', 0x11020: 'n::g'})
        self.assertEqual(struct.unpack('<6I', held), (1, 2, 7, 0x1400, 8, 0x1420))

    def test_a_function_it_cannot_place(self):
        held = bytearray(struct.pack('<4I', 1, 2, 7, 0x11000))
        with contextlib.redirect_stderr(io.StringIO()) as said:
            library(held, image([(0x1000, '_h')]), 0x400, {0x11000: 'f'})
        self.assertEqual((struct.unpack('<4I', held), said.getvalue().count('.XTLID')), ((1, 2, 7, 0), 1))

    def test_codeview_pointer_follows_the_rebase(self):
        found = image([])
        found.base = 0x400000
        found.directories = [(0, 0)] * 7
        self.assertEqual(codeview(found, -0x3f0000), 0)
        found.directories[6] = (0x401000, 56)
        found.read = lambda address, size: struct.pack('<III', 2 if address == 0x401028 else 1, 64, 0x2000)
        self.assertEqual(codeview(found, -0x3f0000), 0x12000)

    def test_codeview_from_a_linked_debug_directory(self):
        found = image([(0x400800, '_retail_debug_directory')])
        found.base = 0x400000
        found.directories = [(0, 0)] * 7
        found.read = lambda address, size: struct.pack('<III', 2, 64, 0x2040) if address == 0x40080c else bytes(size)
        self.assertEqual(codeview(found, -0x3f0000), 0x12040)
        # Prefer the debug directory emitted by LINK over _retail_debug_directory.
        found.directories[6] = (0x400900, 28)
        self.assertEqual(codeview(found, -0x3f0000), 0)

    def test_the_thread_data(self):
        found = Image.__new__(Image)
        found.directories = [(0, 0)] * 9 + [(0x2000, 24)]
        held = bytearray(struct.pack('<6I', 0x3000, 0x3010, 0x3020, 0x3024, 8, 0))
        thread_data(found, [Part('.rdata', 0x2000, 0x100, held, False)])
        self.assertEqual(struct.unpack('<6I', held), (0, 0, 0x3020, 0x3024, 0x18, 0))


class Executable(unittest.TestCase):
    def parts(self):
        # Code spans pages 0x11 and 0x12. Data starts at 0x12800 on page 0x12. Both
        # inserted files share page 0x13.
        return [Part('.text', 0x11000, 0x1100, b'', False), Part('.data', 0x12800, 0x100, b'', True),
                Part('.XTLID', 0x13000, 0x10, b'', None), Part('$$XTIMAGE', 0x13020, 0x10, b'', None)]

    def test_the_pages_two_sections_share(self):
        self.assertEqual(counted(self.parts()), ([(0, 1), (1, 1), (2, 2), (2, 2)], 3))

    def test_a_page_a_writable_section_shares(self):
        parts = self.parts()
        self.assertEqual([flags(parts, index) & (HEAD_READ_ONLY | TAIL_READ_ONLY | WRITABLE) for index in range(4)],
                         [HEAD_READ_ONLY, WRITABLE, HEAD_READ_ONLY | TAIL_READ_ONLY, HEAD_READ_ONLY | TAIL_READ_ONLY])


if __name__ == '__main__':
    unittest.main()
