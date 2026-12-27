"""Read a PE image and its link.exe map from /MAP and /MAPINFO:FIXUPS.

The map marks functions with f. Symbols in section zero, such as
__tls_array, have numeric values. Each FIXUPS line starts with an offset
from the image base, followed by signed deltas. PE relocations identify
absolute addresses among those fields. Other fields can hold relative
offsets, such as call displacements, or plain numbers.
"""

import bisect
import re
import struct
from collections import defaultdict
from typing import NamedTuple

from config import content, fail, hexa

PUBLIC = re.compile(r' ([0-9a-f]{4}):[0-9a-f]{8} +(\S+) +([0-9a-f]{8}) (.{4})(.*)$')
# Compiler and linker names for literals, constants, vtables, type information,
# exception handlers and tables, initializers, imports and import descriptors. Also
# match names that start with the octal escape \177 in the map.
MADE = re.compile(r'\?\?_[0-9A-Z]|__real@|__xmm@|__(?:ehhandler|unwindfunclet|ehfuncinfo|unwindtable|tryblocktable|catchsym)\$|'
                  r'_?\$E[0-9]+$|__imp_|__TI[0-9]|__CTA[0-9]|__CT\?\?|__IMPORT_DESCRIPTOR_|__NULL_IMPORT_DESCRIPTOR|\\177')
GROUP = re.compile(r' ([0-9a-f]{4}):([0-9a-f]{8}) ([0-9a-f]{8})H (\S+) +(CODE|DATA)$')
LABEL = re.compile(r'\$L[0-9]+')
# IMAGE_REL_BASED_HIGHLOW adjusts a 32-bit word by the change in image base.
HIGHLOW = 3
# Data directory indices in the PE optional header.
IMPORTS, RELOCATIONS, THREAD_DATA = 1, 5, 9


def spelled(symbol):
    """Return the name used in the source and symbols.txt.

    Strip C calling convention decorations and recover C++ scopes,
    including constructors and destructors. Leave compiler-generated
    names, operators and template symbols in their decorated form.
    """
    if MADE.match(symbol):
        return symbol
    if symbol.startswith(('??0', '??1')) and '?$' not in symbol and '@@' in symbol:
        scopes = symbol[3:].split('@@')[0].split('@')
        return '::'.join(reversed(scopes)) + '::' + ('~' if symbol[2] == '1' else '') + scopes[0]
    if symbol.startswith('?'):
        head, _, rest = symbol[1:].partition('@@')
        if not rest or not re.fullmatch(r'[A-Za-z_]\w*(?:@[A-Za-z_]\w*)*', head):
            return symbol
        return '::'.join(reversed(head.split('@')))
    if symbol.startswith(('_', '@')):
        name, at, pushed = symbol[1:].rpartition('@')
        return name if at and pushed.isdigit() else symbol[1:]
    return symbol


def coded(group, section, kind):
    """Check whether a map group belongs to its section's code.

    After /MERGE the map can mark data as CODE. Accept only the section
    name and its $ suffixes.
    """
    return kind == 'CODE' and (group == section or group.startswith(section + '$'))


class Section(NamedTuple):
    """One PE section, with its memory range (start, size) and file range
    (offset, stored)."""

    name: str
    start: int
    size: int
    offset: int
    stored: int
    flags: int


class Placed(NamedTuple):
    """A map symbol and the object file that supplied it."""

    address: int
    symbol: str
    function: bool
    owner: str = ''


class Image:
    """Read the PE at exe and the linker map at path.

    Sections, symbols and code ranges are in address order. starts holds
    the symbol addresses in the same order as symbols. numbers contains
    the values of absolute symbols. Each entry in fields records whether
    a fixup holds an absolute address.

    header is the PE header's file offset. entry and size describe the
    loaded image. Each data directory has an address and a size.
    """

    def __init__(self, exe, path):
        self.data = data = content(exe)
        self.header = header = struct.unpack_from('<I', data, 0x3c)[0] if data[:2] == b'MZ' else 0
        if data[header:header + 4] != b'PE\0\0':
            fail(f'{exe}: not a PE image')
        count, optional = struct.unpack_from('<H12xH', data, header + 6)
        entry, = struct.unpack_from('<I', data, header + 40)
        self.base, = struct.unpack_from('<I', data, header + 52)
        self.entry = self.base + entry
        self.size, = struct.unpack_from('<I', data, header + 80)
        self.directories = [(self.base + start if start else 0, size)
                            for start, size in struct.iter_unpack('<II', data[header + 120:header + 248])]
        self.sections = []
        for index in range(count):
            at = header + 24 + optional + 40 * index
            name = data[at:at + 8].rstrip(b'\0').decode('latin-1')
            size, start, stored, offset = struct.unpack_from('<4I', data, at + 8)
            flags, = struct.unpack_from('<I', data, at + 36)
            if stored and offset + stored > len(data):
                fail(f'{exe}: section {name} stores [{offset:#x}, {offset + stored:#x}), past the file end at {len(data):#x}')
            self.sections.append(Section(name, self.base + start, size, offset, stored, flags))
        self.symbols, self.code, self.numbers, filled = [], [], {}, set()
        for line in content(path).decode('latin-1').splitlines():
            found = PUBLIC.match(line)
            # Skip $L labels. They mark blocks within functions, such as catch blocks.
            if found and not LABEL.fullmatch(found[2]):
                if int(found[1], 16):
                    self.symbols.append(Placed(int(found[3], 16), found[2], 'f' in found[4], found[5].strip()))
                else:
                    self.numbers[found[2]] = int(found[3], 16)
                continue
            group = GROUP.match(line)
            if group and int(group[1], 16) and coded(group[4], self.sections[int(group[1], 16) - 1].name, group[5]):
                start = self.sections[int(group[1], 16) - 1].start + int(group[2], 16)
                self.code.append((start, start + int(group[3], 16)))
            if line.startswith('FIXUPS:'):
                at = 0
                for step in line.split()[1:]:
                    at += int(step, 16) - (1 << 32 if int(step, 16) >> 31 else 0)
                    filled.add(self.base + at)
        if not self.symbols:
            fail(f'{path}: no symbols, so not a map link.exe wrote')
        self.symbols.sort()
        self.starts = [placed.address for placed in self.symbols]
        self.code.sort()
        absolute = set(self.relocated())
        self.fields = {at: at in absolute for at in sorted(filled | absolute)}
        self.field_list = sorted(self.fields)

    def relocated(self):
        """Yield the addresses of words adjusted by the image base."""
        start, size = self.directories[RELOCATIONS]
        table = self.read(start, size) if start else b''
        at = 0
        while at + 8 <= len(table):
            page, length = struct.unpack_from('<II', table, at)
            if length < 8:
                break
            for entry in struct.unpack_from(f'<{(length - 8) // 2}H', table, at + 8):
                if entry >> 12 == HIGHLOW:
                    yield self.base + page + (entry & 0xfff)
            at += length

    def section_of(self, address):
        """Return the section containing address, or None."""
        return next((section for section in self.sections
                     if section.start <= address < section.start + max(section.size, section.stored)), None)

    def read(self, address, size):
        """Read size bytes at address, zero-filling only past the stored section data.

        Return None if the requested range crosses a section boundary or the
        file lacks a stored byte.
        """
        section = self.section_of(address)
        if section is None or address + size > section.start + max(section.size, section.stored):
            return None
        at = address - section.start
        count = max(0, min(size, section.stored - at))
        held = self.data[section.offset + at:section.offset + at + count]
        return held.ljust(size, b'\0') if len(held) == count else None

    def in_code(self, address):
        """Check whether address falls in a code range from the map."""
        index = bisect.bisect_right(self.code, (address, 1 << 32)) - 1
        return index >= 0 and self.code[index][0] <= address < self.code[index][1]

    def code_end(self, address):
        """Return the exclusive end of the code range containing address."""
        index = bisect.bisect_right(self.code, (address, 1 << 32)) - 1
        return self.code[index][1]

    def start_index(self, address):
        """The index in starts of the last symbol at or before address, or -1."""
        return bisect.bisect_right(self.starts, address) - 1

    def next_symbol(self, address):
        """The address of the first symbol after address, or None."""
        index = bisect.bisect_right(self.starts, address)
        return self.starts[index] if index < len(self.starts) else None

    def fields_in(self, start, end):
        """Return the sorted fixup addresses in [start, end)."""
        return self.field_list[bisect.bisect_left(self.field_list, start):bisect.bisect_left(self.field_list, end)]


def function_rows(table, ranges):
    """Classify symbols by retail code range, even if a build omits a function."""
    # These two MASM labels mark data and a shared return instruction.
    labels = {'except_handler3_signature', 'trans_return_top'}
    return [r for r in table if r.name not in labels and any(a <= r.address < b for a, b in ranges)]


def addresses(image, moved, table, functions=True):
    """Count distinct retail addresses. Check every alias at each one."""
    names = defaultdict(set)
    for entry in image.symbols:
        if entry.function == functions and (not functions or image.in_code(entry.address)):
            for name in (entry.symbol, spelled(entry.symbol)):
                names[name].add(entry.address + moved)
    groups = defaultdict(list)
    for row in table:
        if row.name in names:
            groups[row.address].append(row.name)
    for target, aliases in sorted(groups.items()):
        for name in aliases:
            if names[name] != {target}:
                actual = ', '.join(map(hexa, sorted(names[name])))
                fail(f'{name} at {actual}, expected {hexa(target)}')
    return groups
