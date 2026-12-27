"""Check what link.py requires of a link that reports success."""

import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import link


class Link(unittest.TestCase):
    def link(self, written):
        """Link over the files of an earlier link with a driver that exits 0 and writes these suffixes."""
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.image = image = Path(scratch.name, 'default.exe')
        for suffix in ('.exe', '.map'):
            image.with_suffix(suffix).write_text('earlier')

        def run(arguments, scratch):
            for suffix in written:
                image.with_suffix(suffix).write_text('new')
            return 0, ''
        with mock.patch.object(link, 'run', run), mock.patch.object(link.resource, 'setrlimit'), \
                mock.patch.dict(os.environ):
            link.link(image, ['a.obj'])

    def test_a_link_that_writes_both_files_passes(self):
        self.link(('.exe', '.map'))
        self.assertEqual(self.image.read_text() + self.image.with_suffix('.map').read_text(), 'newnew')

    def test_a_driver_that_writes_nothing_fails_and_leaves_no_earlier_link(self):
        for written, missing in (((), 'default.exe or .*default.map'), (('.exe',), 'default.map'), (('.map',), 'default.exe')):
            with self.subTest(written=written):
                with self.assertRaisesRegex(SystemExit, f'exit 0 without writing .*{missing}$'):
                    self.link(written)
                self.assertNotIn('earlier', [path.read_text() for path in self.image.parent.iterdir()])


if __name__ == '__main__':
    unittest.main()
