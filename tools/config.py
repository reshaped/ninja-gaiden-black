"""Read the build tables in config/.

The parser skips blank lines and treats # as the start of a comment.
Each address has a 0x prefix and eight lowercase hex digits. Diagnostics
include the file and line number.

symbols.txt    ADDRESS NAME, ordered by address. A name can be a source
               identifier or a decorated linker symbol. Folded functions
               share an address. Stand-ins used by the optimizer follow
               the address list as "ours NAME".
splits.txt     Sources in link order. Each indented SECTION START END
               assigns [START, END) to the source above it.
data.txt       SOURCE MACRO ADDRESS LENGTH [wide|number|words]. Lengths
               count bytes, excluding any string terminator. The default
               is a narrow string. Numbers take their type from the
               initializer. Assembly sources can import four-byte words.
layout.txt     Code ranges, supplemental data and the places of unnamed blocks.
stub.txt       SOURCE DIGEST, one SHA-256 per source with assigned ranges.
compilers.mk   PATH.warnings lists the compiler warnings allowed for a
               source or directory. Make reads the compiler options.
"""

import functools
import re
import secrets
import sys
from pathlib import Path
from typing import NamedTuple

CONFIG = Path('config')
ADDRESS = re.compile(r'0x[0-9a-f]{8}')
NAME = re.compile(r'[A-Za-z_?$@~][A-Za-z0-9_?$@:~<>]*')
SOURCE = re.compile(r'(?:src|sdk)/(?:[A-Za-z0-9_]+/)*[A-Za-z0-9_.]+\.(?:c|cpp|asm|def)')
SECTION = re.compile(r'[.A-Za-z_$][A-Za-z0-9_$]*')
MACRO = re.compile(r'[A-Z_][A-Z0-9_]*')
DIGEST = re.compile(r'[0-9a-f]{64}')


def fail(*problems):
    """Report each diagnostic with the tool name and exit with status 1."""
    tool = Path(sys.argv[0]).stem
    raise SystemExit('\n'.join(f'{tool}: {line}' for problem in problems for line in str(problem).splitlines()))


def content(path):
    """Read a file or report the path and the OS error."""
    try:
        return Path(path).read_bytes()
    except OSError as error:
        fail(f'{path}: {error.strerror}')


def save(path, data):
    """Write beside the destination and replace it only after a successful write."""
    path = Path(path)
    part = path.with_name(f'{path.name}.{secrets.token_hex(8)}.part')
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        part.write_bytes(data)
        part.replace(path)
    except OSError as error:
        part.unlink(missing_ok=True)
        fail(f'{error.filename or path}: {error.strerror}')


def rows(path):
    """Yield the source location, fields and indentation flag of each nonempty row."""
    for number, line in enumerate(content(path).split(b'\n'), 1):
        try:
            text = line.decode().split('#')[0]
        except UnicodeDecodeError:
            fail(f"{path}:{number}: a byte that isn't UTF-8")
        if text.split():
            yield f'{path}:{number}', text.split(), text[:1] in ' \t'


def hexa(address):
    """Format an address for the build tables."""
    return f'0x{address:08x}'


def address(field, where):
    """Parse an address and report errors at its table row."""
    if not ADDRESS.fullmatch(field):
        fail(f'{where}: {field}: not an address, 0x and eight lowercase hex digits')
    return int(field, 16)


class Symbol(NamedTuple):
    """A row of symbols.txt."""

    address: int
    name: str
    where: str


def symbols(path=CONFIG / 'symbols.txt'):
    """Return the symbols with retail addresses in table order."""
    return named(path)[0]


def ours(path=CONFIG / 'symbols.txt'):
    """Return the set of names unique to this build."""
    return named(path)[1]


def named(path):
    """Separate retail symbols from build-only names."""
    found, own, seen = [], set(), {}
    for where, row, _ in rows(path):
        if len(row) != 2 or not NAME.fullmatch(row[1]):
            fail(f'{where}: not a row: ADDRESS NAME, or ours NAME')
        if row[1] in seen:
            fail(f'{where}: {row[1]} has a row already, at {seen[row[1]]}')
        seen[row[1]] = where
        if row[0] == 'ours':
            own.add(row[1])
            continue
        if own:
            fail(f'{where}: {row[1]} comes after a row of the tree\'s own: those come last')
        found.append(Symbol(address(row[0], where), row[1], where))
        if len(found) > 1 and found[-1].address < found[-2].address:
            fail(f'{where}: {row[1]} comes after {found[-2].name}, out of address order')
    return found, own


class Range(NamedTuple):
    """One source owns [start, end) within this section."""

    section: str
    start: int
    end: int


def splits(path=CONFIG / 'splits.txt'):
    """Map each source to its ranges, preserving link order."""
    found, where_of, placed = {}, {}, []
    source = None
    for where, row, indented in rows(path):
        if not indented:
            if len(row) != 1 or not SOURCE.fullmatch(row[0]):
                fail(f'{where}: not a source: a path under src/ or sdk/, alone at the start of its line')
            source = row[0]
            if source in found:
                fail(f'{where}: {source} is listed already, at {where_of[source]}')
            found[source], where_of[source] = [], where
            continue
        if source is None or len(row) != 3 or not SECTION.fullmatch(row[0]):
            fail(f'{where}: not a range under a source: SECTION START END')
        start, end = address(row[1], where), address(row[2], where)
        if start >= end:
            fail(f'{where}: {row[1]} to {row[2]} holds no byte')
        found[source].append(Range(row[0], start, end))
        placed.append((start, end, source, where))
    placed.sort()
    for (_, end, first, at), (start, _, second, where) in zip(placed, placed[1:]):
        if start < end:
            fail(f'{where}: {second} starts at {hexa(start)}, inside the range of {first} at {at}')
    return found


class Macro(NamedTuple):
    """One imported macro from data.txt."""

    source: str
    name: str
    address: int
    length: int
    kind: str
    where: str


def macros(path=CONFIG / 'data.txt'):
    """Read data.txt. String lengths exclude the terminator."""
    found, seen = [], {}
    for where, row, _ in rows(path):
        if len(row) not in (4, 5) or not SOURCE.fullmatch(row[0]) or not MACRO.fullmatch(row[1]) \
                or not re.fullmatch(r'[0-9]{1,10}', row[3]) or row[4:] not in ([], ['wide'], ['number'], ['words']):
            fail(f'{where}: expected SOURCE MACRO ADDRESS LENGTH [wide|number|words]')
        start, length, kind = address(row[2], where), int(row[3]), (row[4:] or ['text'])[0]
        if not 0 < length < 1 << 32 or start + length > 1 << 32:
            fail(f'{where}: invalid {kind} length {length} at {row[2]}')
        if kind == 'wide' and length % 2:
            fail(f'{where}: wide strings require an even byte count')
        if kind == 'words' and (start % 4 or length % 4):
            fail(f'{where}: expected whole, aligned four-byte words')
        if kind == 'number' and length not in (1, 2, 4, 8):
            fail(f'{where}: expected a 1, 2, 4 or 8 byte number')
        if (row[0], row[1]) in seen:
            fail(f'{where}: {row[0]} has a row for {row[1]} already, at {seen[row[0], row[1]]}')
        seen[row[0], row[1]] = where
        found.append(Macro(row[0], row[1], start, length, kind, where))
    return found


def code_ranges(path=CONFIG / 'layout.txt'):
    """The instruction ranges in the retail image, including their padding."""
    code = []
    for where, row, _ in rows(path):
        if row[0] != 'code':
            continue
        if len(row) != 3:
            fail(f'{where}: expected code START END')
        start, end = (address(field, where) for field in row[1:])
        if start >= end or (code and start < code[-1][1]):
            fail(f'{where}: expected nonempty, disjoint code ranges in address order')
        code.append((start, end))
    if not code:
        fail(f'{path}: no code ranges')
    return code


class DiscRange(NamedTuple):
    """A supplemental data range [start, end) and its pointer locations."""

    start: int
    end: int
    pointers: tuple


def disc_ranges(path=CONFIG / 'layout.txt'):
    """Read the supplemental data ranges in table order."""
    found = []
    for where, row, _ in rows(path):
        if row[0] != 'data':
            continue
        if len(row) < 3:
            fail(f'{where}: not a range: data START END, then the address of each pointer in it')
        start, end, *pointers = (address(field, where) for field in row[1:])
        if start >= end or start % 4 or end % 4:
            fail(f'{where}: expected a range of whole data words')
        if any(at % 4 or not start <= at < end for at in pointers) or len(set(pointers)) != len(pointers):
            fail(f'{where}: each pointer is a word of the range, given once')
        found.append(DiscRange(start, end, tuple(pointers)))
    return found


def recorded(path=CONFIG / 'stub.txt'):
    """Map each source to its recorded digest and location in stub.txt."""
    found = {}
    for where, row, _ in rows(path):
        if len(row) != 2 or not SOURCE.fullmatch(row[0]) or not DIGEST.fullmatch(row[1]):
            fail(f'{where}: not a row: SOURCE DIGEST, 64 lowercase hex digits')
        if row[0] in found:
            fail(f'{where}: {row[0]} has a row already, at {found[row[0]][1]}')
        found[row[0]] = (row[1], where)
    return found


def warnings(path, table=CONFIG / 'compilers.mk'):
    """Use the closest warning list, starting at the file and walking up its path."""
    given = warned(table)
    path = Path(path)
    for place in [path, *path.parents]:
        if str(place) in given:
            return given[str(place)]
    return set()


@functools.cache
def warned(table):
    """Read the allowed compiler warnings by path."""
    return {row[0][:-len('.warnings')]: set(row[2:]) for _, row, _ in rows(table)
            if len(row) >= 2 and row[0].endswith('.warnings') and row[1] == ':='}
