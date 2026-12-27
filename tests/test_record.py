"""Check the digest that record.py computes for each source in the stub build."""

import io
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import coff
from config import Range, Symbol
from image import Image, Placed, Section
from record import hold, made, proved

# Retail code ranges for f in a.c and g in b.c, with exclusive end addresses.
SOURCES = {'src/a.c': [Range('.text', 0x11000, 0x11020)], 'src/b.c': [Range('.text', 0x11020, 0x11040)]}
ROWS = [Symbol(0x11000, 'f', ''), Symbol(0x11020, 'g', '')]


def image(g=0x1020, code=None):
    """Place f at 0x1000 and g at the given address. By default f calls g and
    both return. Pass code to replace the body of f. Fill unused bytes with
    int3.
    """
    held = bytearray(b'\xcc' * 0x100)
    f = code or b'\xe8' + struct.pack('<i', g - 0x1005) + b'\xc3'
    held[0:len(f)] = f
    held[g - 0x1000] = 0xc3
    found = Image.__new__(Image)
    found.base = 0
    found.data = bytes(held)
    found.sections = [Section('.text', 0x1000, 0x100, 0, 0x100, 0)]
    found.symbols = [Placed(0x1000, '_f', True), Placed(g, '_g', True)]
    found.starts = [0x1000, g]
    found.code = [(0x1000, 0x1100)]
    found.fields = {0x1001: False}
    found.field_list = [0x1001]
    return found


class Record(unittest.TestCase):
    def test_the_same_build(self):
        self.assertEqual(made(image(), ROWS, SOURCES), made(image(), ROWS, SOURCES))

    def test_a_byte_of_one_source(self):
        # Replace the final ret in f with a nop.
        code = b'\xe8' + struct.pack('<i', 0x1020 - 0x1005) + b'\x90'
        before, after = made(image(), ROWS, SOURCES), made(image(code=code), ROWS, SOURCES)
        self.assertNotEqual(before['src/a.c'], after['src/a.c'])
        self.assertEqual(before['src/b.c'], after['src/b.c'])

    def test_a_function_moved(self):
        # Move g from 0x1020 to 0x1040 and keep f calling g.
        self.assertEqual(made(image(), ROWS, SOURCES), made(image(g=0x1040), ROWS, SOURCES))

    def test_a_call_of_another(self):
        moved = image(g=0x1040)
        moved.symbols.append(Placed(0x1020, '_h', True))
        moved.symbols.sort()
        moved.starts = [placed.address for placed in moved.symbols]
        moved.data = moved.data[:0x20] + b'\xc3' + moved.data[0x21:]
        # The call target stays at 0x1020, but h has taken g's place.
        held = bytearray(moved.data)
        held[1:5] = struct.pack('<i', 0x1020 - 0x1005)
        moved.data = bytes(held)
        self.assertNotEqual(made(image(), ROWS, SOURCES)['src/a.c'], made(moved, ROWS, SOURCES)['src/a.c'])

    def test_last_symbol_and_gap(self):
        for offset in (5, 0x20):
            a, b = image(), image()
            b.data = b.data[:offset] + b'\x90' + b.data[offset + 1:]
            if offset == 5:
                a.sections = b.sections = [Section('.text', 0x1000, 0x10, 0, 0x10, 0),
                                           Section('X', 0x1020, 0x10, 0x20, 0x10, 0)]
            self.assertNotEqual(made(a, ROWS, SOURCES), made(b, ROWS, SOURCES))

    def test_split_relocation(self):
        linked = image()
        linked.field_list = [0x101e]
        linked.fields = {0x101e: True}
        linked.symbols[0] = Placed(0x1000, '_f', False)
        with self.assertRaisesRegex(SystemExit, 'crosses the symbol'):
            made(linked, ROWS, SOURCES)

    def test_only_a_complete_report_allows_recording(self):
        with tempfile.TemporaryDirectory() as scratch:
            proof = Path(scratch) / 'verify.txt'
            for text in ('0 of 0 match\n', 'MATCH  f at 0x00011000\n1 of 1 match\n',
                         'DIFFER global\n0 of 1 match\n'):
                proof.write_text(text)
                with self.assertRaises(SystemExit):
                    proved(proof, SOURCES, ROWS)
            proof.write_text('MATCH  f at 0x00011000\nMATCH  g at 0x00011020\nMATCH  $$XTIMAGE\n'
                             'MATCH  $$XSIMAGE\nMATCH  .XTLID\n5 of 5 match\n')
            self.assertEqual(proved(proof, {**SOURCES, 'empty.c': []}, ROWS), list(SOURCES))

    @patch('sys.stdout', new=io.StringIO())
    def test_discarded_function_needs_a_prelink_definition(self):
        source = 'sdk/xapi/soundtrack.c'
        rows = [Symbol(0x11000, 'XOpenSoundtrackSong', '')]
        calls = ['_sprintf', '__imp__RtlInitAnsiString@8', '__imp__NtCreateFile@36', '_XapiSetLastNTError@4']
        with tempfile.TemporaryDirectory() as scratch:
            directory = Path(scratch)
            path = directory / (source + '.obj')
            path.parent.mkdir(parents=True)
            with self.assertRaisesRegex(SystemExit, 'no symbols survived'):
                made(image(), rows, SOURCES, directory)
            sources = {source: SOURCES['src/a.c']}
            for name, size, count in [('_other', 32, 4), ('_XOpenSoundtrackSong@8', 28, 4),
                                      ('_XOpenSoundtrackSong@8', 32, 3), ('_XOpenSoundtrackSong@8', 32, 4)]:
                writer = coff.Writer()
                writer.add('.text', coff.CODE, bytes(size), [(name, 0, True, True)],
                           [(i * 4, target, coff.REL32) for i, target in enumerate(calls[:count])])
                path.write_bytes(writer.write())
                if name == '_XOpenSoundtrackSong@8' and size == 32 and count == 4:
                    self.assertEqual(made(image(), rows, sources, directory), made(image(), rows, sources))
                else:
                    with self.assertRaises(SystemExit):
                        made(image(), rows, sources, directory)

    def test_complete_baseline(self):
        now = made(image(), ROWS, {**SOURCES, 'empty.c': []})
        self.assertEqual(list(now), list(SOURCES))
        with tempfile.TemporaryDirectory() as scratch:
            record = Path(scratch) / 'stub.txt'
            full = ''.join(f'{name} {digest}\n' for name, digest in now.items())
            record.write_text(full)
            self.assertEqual(list(hold(now, record)), list(now))
            for text in ('# empty\n', full.splitlines()[0], full.replace('a.c', 'c.c'), full.replace(now['src/a.c'], '0'*64)):
                record.write_text(text)
                with self.assertRaises(SystemExit):
                    hold(now, record)


if __name__ == '__main__':
    unittest.main()
