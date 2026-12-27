"""Read Xbox executable sections at their load addresses."""

import struct
from typing import NamedTuple

from config import content, fail

MAGIC = b'XBEH'
# Retail XOR masks for the entry point and kernel thunk table address.
ENTRY_KEY, THUNK_KEY = 0xa8fc57ab, 0x5b6d40b6
BASE, SECTIONS, SECTION_HEADER = 0x104, 0x11c, 0x38
WRITABLE, PRELOAD, EXECUTABLE, INSERTED, HEAD_READ_ONLY, TAIL_READ_ONLY = 1, 2, 4, 8, 0x10, 0x20


class Section(NamedTuple):
    """The loader zero-fills (size - stored) bytes after the stored section data."""

    name: str
    start: int
    size: int
    offset: int
    stored: int
    flags: int


class Xbe:
    """An Xbox executable with sections in file header order."""

    def __init__(self, path):
        self.data = data = content(path)
        if data[:4] != MAGIC:
            fail(f'{path}: not an Xbox executable')
        if len(data) < SECTIONS + 8:
            fail(f'{path}: truncated Xbox image header')
        self.base, headers_size, image_size, header_size = struct.unpack_from('<4I', data, BASE)
        if not SECTIONS + 8 <= header_size <= headers_size <= min(len(data), image_size):
            fail(f'{path}: invalid Xbox header sizes')
        if self.base + image_size > 1 << 32:
            fail(f'{path}: image exceeds the Xbox address space')
        count, headers = struct.unpack_from('<II', data, SECTIONS)
        table = headers - self.base
        table_end = table + count * SECTION_HEADER
        if not count or table < header_size or table_end > headers_size:
            fail(f'{path}: invalid section table at {table:#x} ({count} entries)')

        self.sections = []
        for index in range(count):
            flags, start, size, offset, stored, named = struct.unpack_from('<6I', data, table + SECTION_HEADER * index)
            at = named - self.base
            if not table_end <= at < headers_size:
                fail(f'{path}: section {index} name at {at:#x} outside the section names')
            end = data.find(b'\0', at, headers_size)
            if end < 0:
                fail(f'{path}: unterminated name for section {index}')
            name = data[at:end].decode('latin-1')
            if not size or start < self.base + headers_size or start + size > self.base + image_size:
                fail(f'{path}: section {index} outside the image')
            if stored > size or (stored and offset < headers_size) or offset + stored > len(data):
                fail(f'{path}: invalid file range [{offset:#x}, {offset + stored:#x}) for section {index}')
            self.sections.append(Section(name, start, size, offset, stored, flags))

        loaded = sorted((s.start, s.start + s.size) for s in self.sections)
        stored = sorted((s.offset, s.offset + s.stored) for s in self.sections if s.stored)
        for ranges in (loaded, stored):
            if any(end > following for (_, end), (following, _) in zip(ranges, ranges[1:])):
                fail(f'{path}: overlapping Xbox sections')

    def section_of(self, address):
        """Return the section containing the loaded address, or None."""
        return next((section for section in self.sections if section.start <= address < section.start + section.size), None)

    def read(self, address, size):
        """Read a range within one loaded section. Return None for an invalid range."""
        section = self.section_of(address)
        if section is None or size < 0 or address + size > section.start + section.size:
            return None
        at = address - section.start
        count = max(0, min(size, section.stored - at))
        offset = section.offset + at
        held = self.data[offset:offset + count]
        if len(held) != count:
            return None
        return held.ljust(size, b'\0')
