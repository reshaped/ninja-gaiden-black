"""Exercise the setup recipe in an isolated checkout with a synthetic XBE."""

import hashlib
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import direct
import setup
import verify


class Setup(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        (root / 'tools').mkdir()
        for path in ('Makefile', 'tools/setup.py', 'tools/config.py'):
            shutil.copyfile(path, root / path)
        self.addCleanup(os.chdir, Path.cwd())
        os.chdir(root)
        self.target = Path('orig/default.xbe')
        self.target.parent.mkdir()
        self.payload = b'synthetic disc'
        self.target.write_bytes(self.payload)
        digest = hashlib.sha256(self.payload).hexdigest()
        Path('SHA256SUMS').write_text(f'{digest}  {self.target}\n')

    def recipe(self, source, success=True):
        make = shutil.which('gmake') or 'make'
        result = subprocess.run([make, 'setup', f'XBE={source}'], capture_output=True, text=True,
                                env={k: v for k, v in os.environ.items() if k not in ('MAKEFLAGS', 'MAKELEVEL')})
        self.assertEqual(result.returncode == 0, success, result.stderr)
        self.assertEqual(list(self.target.parent.iterdir()), [self.target])

    def test_a_comparison_needs_the_released_bytes(self):
        setup.released(self.payload, self.target)
        with self.assertRaisesRegex(SystemExit, 'orig/default.xbe: expected default.xbe from the North American disc'):
            setup.released(self.payload + b'\0', self.target)

    def test_existing_copy_and_aliases(self):
        link = Path('link')
        link.symlink_to(self.target)
        alias = Path('hardlink')
        alias.hardlink_to(self.target)
        for source in (self.target, self.target.resolve(), link, alias):
            with self.subTest(source=source):
                self.recipe(source)
                self.assertEqual(self.target.read_bytes(), self.payload)
                self.assertTrue(alias.samefile(self.target))

    def test_external_path(self):
        source = Path("Ryu's $disc.xbe")
        source.write_bytes(self.payload)
        self.target.write_bytes(b'old')
        self.recipe(source)
        self.assertEqual(self.target.read_bytes(), self.payload)
        self.assertEqual(source.read_bytes(), self.payload)

    def test_invalid_input_keeps_both_copies(self):
        self.recipe('missing', False)
        source = Path('bad.xbe')
        source.write_bytes(b'wrong release')
        self.recipe(source, False)
        self.assertEqual(source.read_bytes(), b'wrong release')
        self.assertEqual(self.target.read_bytes(), self.payload)
        self.target.write_bytes(b'wrong release')
        self.recipe(self.target, False)
        self.assertEqual(self.target.read_bytes(), b'wrong release')

    def test_interrupted_copy(self):
        source = Path('disc.xbe')
        source.write_bytes(self.payload)
        with patch.object(shutil, 'copyfileobj', side_effect=OSError('interrupted')):
            with self.assertRaises(OSError):
                setup.install(source)
        self.assertEqual(list(self.target.parent.iterdir()), [self.target])
        self.assertEqual(self.target.read_bytes(), self.payload)
        self.assertEqual(source.read_bytes(), self.payload)

    def test_failed_replacement_keeps_both_copies(self):
        source = Path('disc.xbe')
        source.write_bytes(self.payload)
        self.target.write_bytes(b'old')
        with patch.object(Path, 'replace', side_effect=OSError('cannot replace')):
            with self.assertRaises(OSError):
                setup.install(source)
        self.assertEqual(list(self.target.parent.iterdir()), [self.target])
        self.assertEqual(self.target.read_bytes(), b'old')
        self.assertEqual(source.read_bytes(), self.payload)

    def test_ambiguous_manifest(self):
        manifest = Path('SHA256SUMS')
        manifest.write_text(manifest.read_text() * 2)
        self.recipe(self.target, False)
        self.assertEqual(self.target.read_bytes(), self.payload)


class Comparisons(unittest.TestCase):
    def test_no_comparison_accepts_another_file(self):
        # Make hashes orig/ only when it's newer than its stamp, so each command does it too.
        other = SimpleNamespace(data=b'another release')
        for module, run, arguments, argv in (
                (direct, direct.check, (), ()),
                (verify, verify.main, (), ('a.exe', 'a.map', 'a.xbe', 'orig/default.xbe', 'probes'))):
            with self.subTest(module=module.__name__), patch('sys.argv', [module.__name__, *argv]), \
                    patch.object(module, 'Image'), patch.object(module, 'Xbe', return_value=other), \
                    self.assertRaisesRegex(SystemExit, 'orig/default.xbe: expected default.xbe from the North American disc'):
                run(*arguments)
