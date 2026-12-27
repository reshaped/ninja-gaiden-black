"""Check the files Git would ship, including anything added with git add -f."""

import os
import subprocess
import unittest
from pathlib import Path
from xml.etree import ElementTree

from leaks import binary

ROOT = Path(__file__).resolve().parents[1]
CRT_INCLUDES = {
    'sdk/libcmt/math/trans.inc',
    'sdk/libcmt/seh/seh.inc',
    'sdk/libcmt/string/string.inc',
}
KERNEL_IMPORTS = 'sdk/xboxkrnl/xboxkrnl.def'
LOCAL_PATHS = ('build', 'orig', 'tools/msvc71', 'tools/llvm', 'tools/wibo', 'tools/wibo.txt')
LOCAL_FORMATS = (
    '.inc', '.exe', '.dll', '.obj', '.lib', '.pdb', '.map', '.cod', '.lst', '.ilk', '.exp',
    '.xbe', '.xbx', '.xpr', '.xmv', '.dds', '.sfd', '.adx', '.aix', '.afs', '.wma', '.bin',
    '.dat', '.db', '.iso', '.xiso', '.cci', '.cso', '.zip', '.7z', '.rar', '.tar', '.gz',
    '.tgz', '.xz', '.bz2', '.cab', '.whl', '.part', '.o', '.a', '.dylib', '.ttf', '.xwb', '.xsb',
    '.ins', '.def', '.png', '.jpg', '.jpeg', '.gif', '.bmp', '.tga', '.tif', '.tiff', '.heic', '.webp',
    '.mov', '.mp4', '.m4v', '.wav', '.aif', '.aiff', '.caf', '.m4a', '.sqlite', '.sqlite-wal',
    '.sqlite-shm', '.sqlite-journal', '.observed', '.log',
)
# macOS keeps each of these as a folder of files.
LOCAL_FOLDERS = ('.app/', '.dsym/', '.gputrace/')


class Distribution(unittest.TestCase):
    def check_path(self, path):
        if path in ('orig/.gitkeep', KERNEL_IMPORTS) or path in CRT_INCLUDES:
            return
        lower = path.lower()
        if any(lower == root or lower.startswith(root + '/') for root in LOCAL_PATHS):
            self.fail('local game, build or toolchain path')
        if lower.endswith(LOCAL_FORMATS) or any(folder in lower for folder in LOCAL_FOLDERS):
            self.fail('generated include, binary, archive, picture, recording or profile')

    def check_contents(self, path, data):
        # Keep rejected bytes out of assertion messages.
        if path == 'orig/.gitkeep':
            self.assertEqual(len(data), 0, 'expected an empty placeholder')
        if binary(data):
            self.fail('binary content')
        if path.lower().endswith('.svg'):
            svg = ElementTree.fromstring(data)
            tags = {node.tag.rsplit('}', 1)[-1] for node in svg.iter()}
            if tags & {'image', 'feImage'} or b'data:image/' in data.lower():
                self.fail('embedded image in SVG')

    def read_blob(self, git, oid):
        git.stdin.write(oid + b'\n')
        git.stdin.flush()
        found, kind, size = git.stdout.readline().split()
        self.assertEqual((found, kind), (oid, b'blob'))
        data = git.stdout.read(int(size))
        self.assertEqual(git.stdout.read(1), b'\n')
        return data

    def test_local_files_are_ignored_and_refused(self):
        paths = [f'pictures/a{ending}' for ending in (*LOCAL_FORMATS, *map(str.upper, LOCAL_FORMATS))]
        paths += [f'pictures/a{folder}Contents/Info.plist' for folder in LOCAL_FOLDERS]
        for path in paths:
            with self.subTest(path=path), self.assertRaises(AssertionError):
                self.check_path(path)
        if (ROOT / '.git').exists():
            ignored = subprocess.run(['git', '-c', 'core.ignorecase=false', 'check-ignore', '--no-index', '--stdin'], cwd=ROOT,
                                     capture_output=True, text=True, input='\n'.join(paths)).stdout.splitlines()
            # The rules for downloads cover only the folder that make puts them in.
            self.assertEqual([path for path in paths if path not in ignored and
                              not path.lower().endswith(('.whl', '.part'))], [])

    @unittest.skipUnless((ROOT / '.git').exists(), 'source archive has no Git index')
    def test_tracked_files(self):
        index = subprocess.check_output(['git', 'ls-files', '--stage', '-z'], cwd=ROOT)
        # Read the staged blobs in one Git process. A working copy can differ from the index.
        with subprocess.Popen(['git', 'cat-file', '--batch'], cwd=ROOT,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE) as git:
            for entry in index.split(b'\0')[:-1]:
                metadata, name = entry.split(b'\t', 1)
                mode, oid, stage = metadata.split()
                path = os.fsdecode(name)
                with self.subTest(path=path):
                    self.assertEqual(stage, b'0', 'unmerged file')
                    self.assertIn(mode, (b'100644', b'100755'), 'expected a regular file')
                    self.check_path(path)
                    self.check_contents(path, self.read_blob(git, oid))
        self.assertEqual(git.returncode, 0)
