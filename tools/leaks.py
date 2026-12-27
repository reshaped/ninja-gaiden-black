"""Compare what Git would ship with the game on your disc.

    python3 tools/leaks.py [--disc DIRECTORY] [RANGE]

Read the staged files, or with a RANGE such as origin/develop..HEAD the
message and the files of each of its commits. Report each run of numbers and
each six words in a row that the game holds too, by path, line, length and
kind. The value itself is never printed. A binary file is reported whatever
it holds.

The executable is orig/default.xbe, here or in the main worktree. --disc adds
the files of an extracted disc, except for movies, music and programs. With
neither the check is skipped.

A run is three numbers or more that are too rare together to agree by chance.
They count as words, floats, halves or bytes, with their signs as written or
all turned around, and in either byte order. config/leaks.txt lists the runs
that may stay, each with its length and a reason.

The check cannot see
  - one or two numbers, a short text, a name or six very short words
  - numbers that are rounded, scaled, reordered or stored in mixed widths
  - numbers with others between them, as in the cases of a switch or an index
  - numbers with only some signs turned, as when one axis is mirrored
  - bytes written as \\x escapes, a hex dump or base64
  - a translation, a paraphrase, a digest, a drawing or a picture
  - what the disc compresses, its movies, its music and its other programs
  - in the disc's other files, 32-bit numbers off a four-byte boundary, 16-bit
    numbers at an odd offset and other runs under 12 bytes off such a boundary
  - numbers that the original compiled into code
A clean result is no proof. Read what you copied by hand.
"""

import sys

if sys.version_info < (3, 11):
    sys.exit('leaks: this needs Python 3.11 or later. CONTRIBUTING.md says how to get it on a Mac')

import argparse
import bisect
import os
import re
import struct
import subprocess
from collections import Counter, defaultdict
from fnmatch import fnmatchcase
from itertools import compress, count
from pathlib import Path
from typing import NamedTuple

import setup
from config import CONFIG, code_ranges, fail, macros, rows, symbols
from readonly import real_layout
from xbe import Xbe

GAME = Path('orig/default.xbe')
# These hold no data that a source could repeat, or are too large to read.
UNREAD = ('.sfd', '.xmv', '.aix', '.adx', '.wma', '.xbe')
UNREAD_NAMES = ('bgm.afs',)
CHUNK, OVERLAP = 1 << 24, 1 << 12

NUMBER = re.compile(r'(?<![\w.])(?P<sign>-?) ?(?:0[xX](?P<hex>[0-9a-fA-F]+)|'
                    r'(?P<real>\d+\.\d*(?:[eE][-+]?\d+)?|\.\d+)|(?P<whole>\d+))[fFuUlL]*(?![\w.]\w)')
LINK = re.compile(r'\]\([^)\n]*\)|https?://\S+')
GAP = 4  # Numbers this many lines apart don't belong together.
# Bits of evidence in a run. A disc has far more to agree with by chance.
NEED, DISC_NEED = 32, 38
SEED = 12  # bits in the 64 that find it
REPEATS = 50  # A pattern found more often in one part of the game is a filler.

# How the game's files, programs, archives and pictures begin.
SIGNATURES = (
    b'XBEH', b'XPR0', b'XPR1', b'DDS ', b'MZ', b'\x7fELF', b'!<arch>\n', b'Microsoft C/C++ MSF',
    b'PK\x03\x04', b'Rar!\x1a\x07', b'7z\xbc\xaf\x27\x1c', b'\x1f\x8b', b'\x89PNG\r\n\x1a\n',
    b'\xff\xd8\xff', b'GIF87a', b'GIF89a',
)

ESCAPE = re.compile(r'\\[nrt]')
WORD = re.compile(r'[^\W\d_]\w+')
PLAIN = re.compile(rb'[ -~\t\r\n]{20,}')
WIDE = re.compile(rb'(?:[ -~\t\r\n]\0){20,}')
PHRASE, LETTERS = 6, 20  # Six short words are common English.


class Run(NamedTuple):
    """Numbers in a row, packed as the game may hold them."""

    commit: str
    path: str
    lines: tuple
    values: tuple
    width: int
    packed: bytes


class Found(NamedTuple):
    """Numbers or words of a file that the game has too, or a binary file, which has no place."""

    path: str
    line: int
    last: int
    length: int
    kind: str
    place: str
    commit: str


def rate(values):
    """Return the bits of evidence in a run. Common values, repeats and even or small steps have none."""
    total, seen, before, step = 0, set(), None, None
    for value in values:
        size = abs(value)
        whole = int(size) if size == int(size) else 0
        common = size == whole and (not whole & (whole - 1) or not whole & (whole + 1))
        near = isinstance(value, int) and before is not None and abs(value - before) <= 2
        even = near or before is not None and value - before == step
        if not common and not even and size not in seen:
            digits = f'{size:.9g}'.partition('e')[0].replace('.', '').strip('0')
            total += min(3.3 * len(digits), (whole // (whole & -whole)).bit_length() if whole else 24) + 1
        seen.add(size)
        before, step = value, None if before is None else value - before
    return total


def groups(text, addresses=False):
    """Yield the numbers of a file with their lines, split where many lines have none.

    The build tables write addresses of the image with eight digits. Leave them out if asked."""
    text = LINK.sub(lambda link: ' ' * len(link[0]), text)
    group, line, at = [], 1, 0
    for found in NUMBER.finditer(text):
        line += text.count('\n', at, found.start())
        at = found.start()
        hexadecimal, real, whole = found['hex'], found['real'], found['whole']
        value = int(hexadecimal, 16) if hexadecimal else float(real) if real else int(whole)
        if addresses and len(hexadecimal or '') == 8 and 0x10000 <= value < 0xdc7000:
            continue
        if group and line - group[-1][1] > GAP:
            yield group
            group = []
        if value < 1 << 32:
            group.append((-value if found['sign'] else value, line))
    if group:
        yield group


def packings(group):
    """Yield the numbers and the bytes that a group can be in the game."""
    values = [value for value, _ in group]
    ways = [('word', 4)]
    if any(isinstance(value, int) for value in values):
        ways += [('float', 4), ('half', 2), ('byte', 1)]
    for way, width in ways:
        for sign in (1, -1):
            for order in '<>' if width > 1 else '<':
                part = []
                for number in [*group, None]:
                    code = number and pack(number[0] * sign, way, width, order)
                    if code:
                        part.append((*number, code))
                    elif part:
                        if len(part) >= 3 and len(part) * width >= 8:
                            yield width, part
                        part = []


def pack(value, way, width, order):
    if way == 'float' or isinstance(value, float):
        return struct.pack(order + 'f', value) if width == 4 and abs(value) < 3e38 else None
    if not -1 << 8 * width - 1 <= value < 1 << 8 * width:
        return None
    return (value & (1 << 8 * width) - 1).to_bytes(width, 'little' if order == '<' else 'big')


class Numbers:
    """The runs of every file, by each 64 bits in them."""

    def __init__(self):
        self.runs, self.seen, self.keys, self.more = [], set(), {}, defaultdict(list)

    def add(self, commit, path, text):
        for group in groups(text, path.startswith('config/')):
            known = path, tuple(value for value, _ in group)
            if len(group) < 3 or known in self.seen or rate(known[1]) < NEED:
                continue
            self.seen.add(known)
            for width, part in packings(group):
                values, lines, codes = zip(*part)
                if rate(values) < NEED:
                    continue
                run = len(self.runs)
                self.runs.append(Run(commit, path, lines, values, width, b''.join(codes)))
                for at in range(len(values) - 8 // width + 1):
                    if rate(values[at:at + 8 // width]) >= SEED:
                        key = int.from_bytes(self.runs[run].packed[at * width:at * width + 8], 'little')
                        if self.keys.setdefault(key, (run, at)) != (run, at):
                            self.more[key].append((run, at))

    def search(self, data, phases, need):
        """Yield the run, its first and last number and the offset of each match."""
        covered = {}
        for phase in phases:
            cells = memoryview(data)[phase:len(data) - (len(data) - phase) % 8].cast('Q')
            hits = [(phase + 8 * at, cells[at]) for at in compress(count(), map(self.keys.__contains__, cells))]
            times = Counter(key for _, key in hits)
            for offset, key in hits:
                for number, at in (self.keys[key], *self.more.get(key, ())) if times[key] <= REPEATS else ():
                    run = self.runs[number]
                    start = offset - at * run.width
                    if covered.get((number, start), 0) > at:
                        continue
                    first, end = at, at
                    while first and same(run, first - 1, data, start):
                        first -= 1
                    while end < len(run.values) and same(run, end, data, start):
                        end += 1
                    covered[number, start] = end
                    if end - first >= 3 and rate(run.values[first:end]) >= need:
                        yield run, first, end - 1, start + first * run.width


def same(run, at, data, start):
    low, high = at * run.width, (at + 1) * run.width
    return start + low >= 0 and data[start + low:start + high] == run.packed[low:high]


def binary(data):
    return b'\0' in data or data.startswith(SIGNATURES)


def spoken(text):
    """Return the line and the lower case of each word."""
    lines = ESCAPE.sub(' ', text).split('\n')
    return [(line, word.lower()) for line, part in enumerate(lines, 1) for word in WORD.findall(part)]


def phrases(words):
    return zip(*(words[first:] for first in range(PHRASE)))


class Check:
    """Files of the repository, to compare with each part of the game in turn."""

    def __init__(self):
        self.numbers, self.texts, self.phrases, self.found = Numbers(), [], {}, []

    def add(self, commit, path, data):
        if binary(data):
            self.found.append(Found(path, 1, 1, len(data), 'bytes of binary content', '', commit))
            return
        text = data.decode(errors='replace')
        self.numbers.add(commit, path, text)
        self.texts.append((commit, path, text))

    def compare(self, data, place, phases=range(8), need=NEED):
        for run, first, last, offset in self.numbers.search(data, phases, need):
            self.found.append(Found(run.path, run.lines[first], run.lines[last], last - first + 1,
                                    f'numbers of {8 * run.width} bits', place(offset), run.commit))
        for pattern in PLAIN, WIDE:
            for found in pattern.finditer(data):
                words = [word for _, word in spoken(found[0].replace(b'\0', b'').decode('ascii'))]
                for phrase in phrases(words):
                    self.phrases.setdefault(phrase, place(found.start()))

    def finish(self, allow):
        """Return one match for each spot that no row allows."""
        for commit, path, text in self.texts:
            said = spoken(text)
            for at, phrase in enumerate(phrases([word for _, word in said])):
                if phrase in self.phrases and len(''.join(phrase)) >= LETTERS:
                    self.found.append(Found(path, said[at][0], said[at + PHRASE - 1][0], PHRASE, 'words in a row',
                                            self.phrases[phrase], commit))
        kept = []
        for found in sorted(set(self.found), key=lambda found: (found.commit, found.path, found.line, -found.length)):
            if any(fnmatchcase(found.path, path) and fnmatchcase(found.place, place) and found.length <= most
                   for path, place, most in allow):
                continue
            before = kept[-1] if kept else None
            if not before or (before.commit, before.path) != (found.commit, found.path) or found.line > before.last:
                kept.append(found)
        return kept


class Executable:
    """The data of default.xbe, without its code and the constants LINK pooled for it."""

    def __init__(self, path):
        self.xbe = Xbe(path)
        data = bytearray(self.xbe.data)
        for start, end in code_ranges() + [(start, start + size) for start, size in real_layout()]:
            for section in self.xbe.sections:
                low, high = max(start, section.start), min(end, section.start + section.stored)
                if low < high:
                    data[section.offset + low - section.start:section.offset + high - section.start] = bytes(high - low)
        self.data = bytes(data)
        self.names = sorted([(macro.address, macro.name) for macro in macros()] +
                            [(symbol.address, symbol.name) for symbol in symbols()])

    def place(self, offset):
        """Name the import or the symbol before an offset of the file."""
        for section in self.xbe.sections:
            if section.offset <= offset < section.offset + section.stored:
                address = section.start + offset - section.offset
                at = bisect.bisect(self.names, address, key=lambda name: name[0]) - 1
                return self.names[at][1] if at >= 0 else section.name
        return 'header'


def git(*words, given=None):
    result = subprocess.run(['git', *words], input=given, capture_output=True)
    if result.returncode:
        fail(result.stderr.decode(errors='replace').strip() or f'git {words[0]}: failed')
    return result.stdout


def original():
    """Find a verified default.xbe, here or in the main worktree."""
    common = git('rev-parse', '--path-format=absolute', '--git-common-dir').decode().strip()
    for path in GAME, Path(common).parent / GAME:
        if path.is_file():
            with path.open('rb') as stream:
                setup.verify(stream, setup.release_hash(), path)
            return path
    return None


def staged():
    entries = []
    for entry in git('ls-files', '--stage', '-z').split(b'\0')[:-1]:
        head, name = entry.split(b'\t', 1)
        entries.append(('', name, *head.split()[:2]))
    yield from blobs(entries)


def pushed(revisions):
    """Yield each message and each file in a range of commits. A merge is compared with each parent."""
    commits = git('rev-list', '--reverse', '--end-of-options', revisions, '--').split()
    for commit in commits:
        yield commit[:10].decode(), 'message', git('show', '-s', '--format=%B', commit.decode())
    fields = iter(git('diff-tree', '--stdin', '-r', '-m', '--root', '--raw', '--no-renames', '-z',
                      given=b'\n'.join(commits) + b'\n').split(b'\0')[:-1])
    entries, commit = [], ''
    for field in fields:
        if field.startswith(b':'):
            _, mode, _, oid, _ = field.split()
            entries.append((commit, next(fields), mode, oid))
        else:
            commit = field[:10].decode()
    yield from blobs(entries)


def blobs(entries):
    """Read the regular files among these entries, each version of a path once."""
    seen = set()
    with subprocess.Popen(['git', 'cat-file', '--batch'], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as reader:
        for commit, name, mode, oid in entries:
            if mode in (b'100644', b'100755') and (name, oid) not in seen:
                seen.add((name, oid))
                reader.stdin.write(oid + b'\n')
                reader.stdin.flush()
                size = int(reader.stdout.readline().split()[2])
                yield commit, os.fsdecode(name), reader.stdout.read(size)
                reader.stdout.read(1)


def permitted(path=CONFIG / 'leaks.txt'):
    """Read the path, the place and the greatest length of the matches that may stay."""
    found = []
    for where, row, _ in rows(path):
        if len(row) < 4 or not row[2].isdecimal():
            fail(f'{where}: expected PATH PLACE LENGTH and a reason')
        found.append((*row[:2], int(row[2])))
    return found


def shown(found):
    """Describe a match without its value."""
    lines = f'{found.line}-{found.last}' if found.last > found.line else found.line
    place = f', as in {found.place}' if found.place else ''
    return f'{found.commit and found.commit + ":"}{found.path}:{lines}: {found.length} {found.kind}{place}'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--disc', type=Path, metavar='DIRECTORY', help='also read the files of this extracted disc')
    parser.add_argument('range', nargs='?', metavar='RANGE', help='read these commits instead of the staged files')
    options = parser.parse_args()
    game = original()
    if not game and not options.disc:
        print('leaks: skipped, there is no orig/default.xbe to compare with')
        return
    files = [path for path in sorted(options.disc.rglob('*')) if path.is_file() and
             path.suffix.lower() not in UNREAD and path.name.lower() not in UNREAD_NAMES] if options.disc else []
    if options.disc and not files:
        fail(f'{options.disc}: expected the files of an extracted disc')
    check, read = Check(), 0
    for read, item in enumerate(pushed(options.range) if options.range else staged(), 1):
        check.add(*item)
    if game:
        executable = Executable(game)
        check.compare(executable.data, executable.place)
    for path in files:
        with path.open('rb') as stream:
            for base in range(0, max(path.stat().st_size - OVERLAP, 1), CHUNK):
                stream.seek(base)
                check.compare(stream.read(CHUNK + OVERLAP), lambda _: path.name, (0, 4), DISC_NEED)
    found = check.finish(permitted())
    if found:
        fail(*map(shown, found), f'{len(found)} matches or binary files. See CONTRIBUTING.md, "Data from the game"')
    against = ' and '.join(['the executable'] * bool(game) + [f'{len(files)} files of the disc'] * bool(files))
    print(f'leaks: {read} files and messages compared with {against}, no match')


if __name__ == '__main__':
    main()
