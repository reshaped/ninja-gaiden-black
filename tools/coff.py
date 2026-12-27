"""Prepare i386 COFF inputs for the link.

Leave the /GL game objects intact. For separately compiled libraries, LINK needs
a public COMDAT key for each item in /ORDER. MSVC already packages each C
function separately. Keep each MASM file in one section with its internal entry
points and labels.
"""

import struct
from collections import defaultdict
from typing import NamedTuple

from config import fail

CODE, COMDAT = 0x20, 0x1000
UNINITIALIZED_DATA = 0x80
IMAGE_COMDAT_SELECT_NODUPLICATES = 1
IMAGE_COMDAT_SELECT_LARGEST = 6
ALIGNMENT = 0xf00000
EXTERNAL, STATIC, FUNCTION = 2, 3, 0x20
SYMBOL = struct.Struct('<8sIhHBB')


class Symbol(NamedTuple):
    index: int
    name: str
    value: int
    kind: int
    storage: int
    auxiliary: int


class Section(NamedTuple):
    header: int
    name: str
    size: int
    offset: int
    relocations: int
    count: int
    flags: int


class Object:
    def __init__(self, path, data):
        self.path = path
        self.data = bytearray(data)
        if len(data) < 20:
            fail(f'{path}: truncated object')
        machine, count, _, table, entries, optional, _ = struct.unpack_from('<HHIIIHH', data)
        strings = table + entries * SYMBOL.size
        if machine != 0x14c or optional or table < 20 + 40 * count or strings + 4 > len(data):
            fail(f'{path}: expected an i386 COFF object')
        self.table, self.strings = table, strings

        def string(offset):
            start = strings + offset
            end = data.find(b'\0', start)
            if offset < 4 or end < 0:
                fail(f'{path}: invalid string table offset {offset}')
            return data[start:end]

        self.sections = {}
        self.has_lines = False
        self.symbols = defaultdict(list)
        for number in range(1, count + 1):
            at = 20 + 40 * (number - 1)
            name = data[at:at + 8].rstrip(b'\0').decode('latin-1')
            if name.startswith('/') and name[1:].isdigit():
                name = string(int(name[1:])).decode('latin-1')
            size, offset, relocs, moved, lines, flags = struct.unpack_from('<III4xHHI', data, at + 16)
            self.has_lines |= bool(lines)
            if moved == 0xffff or relocs + 10 * moved > table or offset and offset + size > table:
                fail(f'{path}: unsupported section {name}')
            self.sections[number] = Section(at, name, size, offset, relocs, moved, flags)
        index = 0
        while index < entries:
            raw, value, number, kind, storage, aux = SYMBOL.unpack_from(data, self.at(index))
            if raw[:4] == bytes(4):
                raw = string(int.from_bytes(raw[4:], 'little'))
            name = raw.rstrip(b'\0').decode('latin-1')
            self.symbols[number].append(Symbol(index, name, value, kind, storage, aux))
            index += 1 + aux
        if index != entries:
            fail(f'{path}: truncated auxiliary symbol')

    def at(self, index):
        return self.table + SYMBOL.size * index

    def external(self, symbol, name=None):
        """Make a file-local function visible to /ORDER. Generated initializers
        with the same spelling in different objects also need distinct names."""
        if symbol.storage != STATIC or symbol.kind != FUNCTION:
            fail(f'{self.path}: expected a static function, got {symbol.name}')
        at = self.at(symbol.index)
        self.data[at + 16] = EXTERNAL
        if name is not None:
            self.rename(symbol, name)

    def rename(self, symbol, name):
        """Store names up to eight bytes in the symbol. Put longer names in the
        COFF string table.
        """
        at = self.at(symbol.index)
        if len(name) <= 8:
            self.data[at:at + 8] = name.encode().ljust(8, b'\0')
        else:
            struct.pack_into('<II', self.data, at, 0, len(self.data) - self.strings)
            self.data.extend(name.encode() + b'\0')
            struct.pack_into('<I', self.data, self.strings, len(self.data) - self.strings)

    def subsection(self, number, label):
        """Give a section and its symbol the same long name. The section header
        stores a slash followed by the decimal offset into the COFF string
        table.
        """
        self.definition(number)
        if len(label) <= 8:
            fail(f'{self.path}: expected a long subsection name')
        ref = f'/{len(self.data) - self.strings}'.encode()
        if len(ref) > 8:
            fail(f'{self.path}: COFF string table offset too large')
        self.rename(self.symbols[number][0], label)
        section = self.sections[number]
        struct.pack_into('<8s', self.data, section.header, ref)
        self.align(section, 1)

    def align(self, section, alignment):
        if alignment not in (1, 4, 16, 32):
            fail(f'{self.path}: unexpected alignment {alignment}')
        at = section.header + 36
        flags, = struct.unpack_from('<I', self.data, at)
        struct.pack_into('<I', self.data, at, flags & ~ALIGNMENT | alignment.bit_length() << 20)

    def definition(self, number):
        section = self.sections[number]
        if not self.symbols[number]:
            fail(f'{self.path}: no symbols for {section.name}')
        first = self.symbols[number][0]
        if first.name != section.name or first.storage != STATIC or first.auxiliary != 1:
            fail(f'{self.path}: missing section definition for {section.name}')
        return first.index

    def select(self, number, selection):
        """Set the COMDAT selection rule in the section's auxiliary record."""
        section = self.sections[number]
        flags, = struct.unpack_from('<I', self.data, section.header + 36)
        if not flags & COMDAT:
            fail(f'{self.path}: expected COMDAT section {section.name}')
        self.data[self.at(self.definition(number) + 1) + 14] = selection

    def package(self, number, key, selection=IMAGE_COMDAT_SELECT_NODUPLICATES):
        """Make an assembly contribution a COMDAT. Its key
        must immediately follow the section definition and auxiliary record.
        Move that symbol and renumber all affected COFF relocation indices."""
        section = self.sections[number]
        first = self.definition(number)
        dest = first + 2
        if self.has_lines or section.flags & COMDAT or key.storage != EXTERNAL or key.auxiliary or \
                key.index < dest or key not in self.symbols[number]:
            fail(f'{self.path}: invalid assembly key {key.name}')
        struct.pack_into('<I', self.data, section.header + 36, section.flags | COMDAT)
        self.select(number, selection)
        begin, old, end = self.at(dest), self.at(key.index), self.at(key.index + 1)
        self.data[begin:end] = self.data[old:end] + self.data[begin:old]
        for group in self.sections.values():
            for i in range(group.count):
                at = group.relocations + 10 * i + 4
                index, = struct.unpack_from('<I', self.data, at)
                if dest <= index <= key.index:
                    struct.pack_into('<I', self.data, at, dest if index == key.index else index + 1)

    def pad_code(self, number, count):
        """Append int3 alignment bytes to one contribution before the symbol table."""
        section = self.sections[number]
        if not section.flags & CODE or not section.offset or not 0 < count < 16:
            fail(f'{self.path}: invalid code padding')
        self.replace_body(number, self.data[section.offset:section.offset + section.size] + b'\xcc' * count)

    def replace_body(self, number, body):
        """Append the new contribution before the symbols. All existing
        section and relocation offsets remain valid."""
        section = self.sections[number]
        at = self.at(self.definition(number) + 1)
        struct.pack_into('<I', self.data, at, len(body))
        struct.pack_into('<II', self.data, section.header + 16, len(body), self.table)
        self.data[self.table:self.table] = body
        self.table += len(body)
        self.strings += len(body)
        struct.pack_into('<I', self.data, 8, self.table)

    def divide(self, parts):
        """Split data into sorted $ subsections, one per variable. Keep the
        original symbol indices so code can still reference the variables.
        Append the new section definitions and return a new object. LINK assigns
        final addresses.
        """
        if self.has_lines or any(self.sections[n].flags & CODE or not parts[n] for n in parts):
            fail(f'{self.path}: expected native data without line records')
        # A section symbol stays with the first part. A reference to it with
        # an offset would then name another byte than before.
        divided = {self.definition(n): self.sections[n].name for n in parts}
        for section in self.sections.values():
            for i in range(section.count):
                _, index, _ = struct.unpack_from('<IIH', self.data, section.relocations + 10 * i)
                if index in divided:
                    fail(f'{self.path}: {section.name} refers to the section symbol of {divided[index]}, which moves when divided')
        count = len(self.sections)
        extra = sum(len(group) - 1 for group in parts.values())
        end = 20 + 40 * count
        headers = self.data[:end] + bytes(40 * extra)
        raw = self.data[end:self.table]
        records = self.data[self.table:self.strings]
        strings = self.data[self.strings:]
        for n, section in self.sections.items():
            h = section.header
            if n not in parts:
                for pointer in (h + 20, h + 24, h + 28):
                    old, = struct.unpack_from('<I', headers, pointer)
                    if old:
                        struct.pack_into('<I', headers, pointer, old + 40 * extra)
                continue
            entries = parts[n]
            if not entries or (section.flags & COMDAT and len(entries) > 1) or \
                    {part[0] for part in entries} != set(self.symbols[n][1:]):
                fail(f'{self.path}: cannot divide {section.name}')
            data = self.data[section.offset:section.offset + section.size] if section.offset else bytes(section.size)
            relocations = [struct.unpack_from('<IIH', self.data, section.relocations + 10 * i)
                           for i in range(section.count)]
            covered, moved = 0, 0
            for i, (symbol, length, name, space, flags) in enumerate(entries):
                start, stop = symbol.value, symbol.value + length
                if start < covered or stop > section.size or any(data[covered:start]) or length > space:
                    fail(f'{self.path}: invalid extent for {symbol.name}')
                covered = stop
                if i:
                    count += 1
                    h = 20 + 40 * (count - 1)
                    definition = len(records)
                    records.extend(SYMBOL.pack(b'', 0, count, 0, STATIC, 1) + bytes(SYMBOL.size))
                else:
                    definition = SYMBOL.size * self.definition(n)
                label = len(strings)
                strings.extend(name.encode() + b'\0')
                struct.pack_into('<II', records, definition, 0, label)
                struct.pack_into('<Ih', records, SYMBOL.size * symbol.index + 8, 0, count if i else n)
                if flags & UNINITIALIZED_DATA:
                    if section.offset or section.count:
                        fail(f'{self.path}: initialized input to {name}')
                    offset = 0
                else:
                    offset = len(headers) + len(raw)
                    raw.extend(data[start:stop] + bytes(space - length))
                reloc = len(headers) + len(raw)
                for position, index, kind in relocations:
                    if start <= position and position + 4 <= stop and kind == DIR32:
                        raw.extend(struct.pack('<IIH', position - start, index, kind))
                fixes = (len(headers) + len(raw) - reloc) // 10
                moved += fixes
                struct.pack_into('<IH', records, definition + SYMBOL.size, space, fixes)
                struct.pack_into('<8s8xIII4xH2xI', headers, h, f'/{label}'.encode(), space, offset,
                                 reloc if fixes else 0, fixes, flags | (section.flags & COMDAT))
            if any(data[covered:]) or moved != len(relocations):
                fail(f'{self.path}: uncovered data or relocation in {section.name}')
        struct.pack_into('<H', headers, 2, count)
        struct.pack_into('<II', headers, 8, len(headers) + len(raw), len(records) // SYMBOL.size)
        struct.pack_into('<I', strings, 0, len(strings))
        return headers + raw + records + strings


# IMAGE_REL_I386 references to an address, image offset, section offset or
# displacement from the end of a field.
DIR32, DIR32NB, SECREL, REL32 = 6, 7, 11, 20


class Writer:
    """An i386 object with one contribution per input section. LINK resolves
    external references by name across objects.
    """

    def __init__(self):
        self.sections = []
        self.labels = []
        self.external = set()

    def add(self, name, flags, data, labels=(), fields=()):
        """A label is (name, offset, function, public). Each field is
        (offset, name, relocation kind). The data holds its addend."""
        number = len(self.sections) + 1
        if number > 0x7fff or len(fields) >= 0xffff:
            fail(f'{name}: too many sections or relocations for i386 COFF')
        if flags & COMDAT and (len(labels) != 1 or labels[0][1] or not labels[0][3]):
            fail(f'{name}: expected one public COMDAT key at offset zero')
        for offset, symbol, kind in fields:
            if not 0 <= offset <= len(data) - 4 or kind not in (DIR32, DIR32NB, SECREL, REL32):
                fail(f'{name}: invalid relocation at {offset} for {symbol}')
            self.external.add(symbol)
        for symbol, value, function, public in labels:
            if not 0 <= value <= len(data):
                fail(f'{name}: invalid offset for {symbol}')
            self.labels.append((symbol, value, number, FUNCTION if function else 0, EXTERNAL if public else STATIC))
        self.sections.append((name, flags, data, fields))

    def write(self):
        strings, records, body = bytearray(4), bytearray(), bytearray()
        headers = bytearray(20 + 40 * len(self.sections))

        def label(name, section=False):
            data = name.encode('latin-1')
            if len(data) <= 8:
                return data
            at = len(strings)
            strings.extend(data + b'\0')
            return f'/{at}'.encode() if section else struct.pack('<II', 0, at)

        index = {}
        for name, value, number, kind, storage in self.labels:
            if number > 0 and self.sections[number - 1][1] & COMDAT:
                section, _, data, fields = self.sections[number - 1]
                records.extend(SYMBOL.pack(label(section), 0, number, 0, STATIC, 1))
                records.extend(struct.pack('<IHHIHB3x', len(data), len(fields), 0, 0, 0,
                                           IMAGE_COMDAT_SELECT_NODUPLICATES))
            if storage == EXTERNAL:
                if name in index:
                    fail(f'{name}: duplicate public definition')
                index[name] = len(records) // SYMBOL.size
            records.extend(SYMBOL.pack(label(name), value, number, kind, storage, 0))
        for name in sorted(self.external - index.keys()):
            index[name] = len(records) // SYMBOL.size
            records.extend(SYMBOL.pack(label(name), 0, 0, 0, EXTERNAL, 0))
        for i, (name, flags, data, fields) in enumerate(self.sections):
            offset = len(headers) + len(body)
            body.extend(data)
            reloc = len(headers) + len(body)
            for position, symbol, kind in fields:
                body.extend(struct.pack('<IIH', position, index[symbol], kind))
            struct.pack_into('<8s8xIII4xH2xI', headers, 20 + i * 40, label(name, True), len(data),
                             offset if data else 0, reloc if fields else 0, len(fields), flags)
        struct.pack_into('<HHIIIHH', headers, 0, 0x14c, len(self.sections), 0, len(headers) + len(body),
                         len(records) // SYMBOL.size, 0, 0)
        struct.pack_into('<I', strings, 0, len(strings))
        return headers + body + records + strings
