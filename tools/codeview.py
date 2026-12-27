"""Read CodeView types, variables and relocations from a compiler probe.

The build uses /GL- and /Z7. In .debug$T, type indices start at 0x1000.
Lower indices identify built-in types. Each .debug$S variable record gives
a source name and type index. A relocation on its address field supplies
the decorated symbol.

Each function has its own section. A relocation identifies the target
symbol and the field holds an offset into or past it. For example, the
end of an array can be a reference to the array plus its size. data.py
uses the types for layout. verify.py checks sizes and references.
"""

import struct
from typing import NamedTuple

from config import content, fail

# The low byte of a built-in type index selects its size in bytes, kind and C spelling.
BASIC = {
    0x10: (1, 'signed', 'signed char'), 0x20: (1, 'unsigned', 'unsigned char'), 0x70: (1, 'char', 'char'),
    0x68: (1, 'signed', 'signed char'), 0x69: (1, 'unsigned', 'unsigned char'),
    0x11: (2, 'signed', 'short'), 0x21: (2, 'unsigned', 'unsigned short'), 0x71: (2, 'wide', 'wchar_t'),
    0x72: (2, 'signed', 'short'), 0x73: (2, 'unsigned', 'unsigned short'),
    0x12: (4, 'signed', 'long'), 0x22: (4, 'unsigned', 'unsigned long'), 0x74: (4, 'signed', 'int'),
    0x75: (4, 'unsigned', 'unsigned int'),
    # CodeView gives HRESULT a separate index even though it aliases long.
    0x08: (4, 'signed', 'long'),
    0x13: (8, 'signed', '__int64'), 0x23: (8, 'unsigned', 'unsigned __int64'), 0x76: (8, 'signed', '__int64'),
    0x77: (8, 'unsigned', 'unsigned __int64'),
    0x40: (4, 'float', 'float'), 0x41: (8, 'float', 'double'), 0x30: (1, 'bool', 'bool'),
}
# Leaf codes for the type records in .debug$T.
MODIFIER, POINTER, PROCEDURE, MEMBER_FUNCTION = 0x1001, 0x1002, 0x1008, 0x1009
FIELD_LIST, BITFIELD = 0x1203, 0x1205
ARRAY, CLASS, STRUCTURE, UNION, ENUM = 0x1503, 0x1504, 0x1505, 0x1506, 0x1507
# A separate record defines this forward-declared struct or union.
FORWARD = 0x80
# Pointer modes for data members and member functions.
MEMBER_DATA, MEMBER_CODE = 2, 3
# Member pointer sizes in bytes. Codes 1 to 4 cover data and 5 to 8 cover functions.
# Both groups list single, multiple, virtual and unknown inheritance in that order.
MEMBER_POINTER_SIZES = {1: 4, 2: 4, 3: 8, 4: 12, 5: 4, 6: 8, 7: 12, 8: 16}
# Leaf codes within a field list.
BASE_CLASS, VIRTUAL_BASE, INDIRECT_BASE, CONTINUED, VIRTUAL_TABLE = 0x1400, 0x1401, 0x1402, 0x1404, 0x1409
ENUMERATOR, DATA_MEMBER, STATIC_MEMBER, METHODS, NESTED_TYPE, METHOD = 0x1502, 0x150d, 0x150e, 0x150f, 0x1510, 0x1511
# The method property occupies bits 2 through 4 of the field attributes.
INTRODUCING_VIRTUAL_METHODS = (4, 6)
# Symbol records in .debug$S.
SYMBOLS = 0xf1
# A relative relocation measures from the end of the field to the target, as in a call.
RELATIVE = 0x14
LOCAL_DATA, GLOBAL_DATA = 0x110c, 0x110d
# Each numeric leaf code selects the struct format for the value that follows.
NUMERIC = {0x8000: '<b', 0x8001: '<h', 0x8002: '<H', 0x8003: '<i', 0x8004: '<I', 0x8009: '<q', 0x800a: '<Q'}


class Scalar(NamedTuple):
    """A scalar type with its size in bytes, kind and source spelling.

    The kind is signed, unsigned, char, wide, float, bool, enum, pointer or
    member. For an enum, look up the name of each value in enumerators.
    """

    size: int
    kind: str
    spelled: str
    enumerators: dict = {}


class Array(NamedTuple):
    """The element type and the total size of the array in bytes."""

    size: int
    element: object


class Member(NamedTuple):
    """A member's byte offset, name and type, plus bit position and width
    for a bit-field.
    """

    offset: int
    name: str
    type: object
    bit: int = 0
    width: int = 0


class Record(NamedTuple):
    """A struct or union with its size, name and members in initializer order.

    Nested anonymous structs and unions have an empty member name.
    """

    size: int
    spelled: str
    members: list
    union: bool


def number(data, at):
    """Return the CodeView number at this offset and the next unread offset."""
    value, = struct.unpack_from('<H', data, at)
    if value < 0x8000:
        return value, at + 2
    if value not in NUMERIC:
        fail(f'a CodeView number of kind {value:#x}, which this does not read')
    return struct.unpack_from(NUMERIC[value], data, at + 2)[0], at + 2 + struct.calcsize(NUMERIC[value])


def text(data, at):
    """Return the string and the offset just past its terminating NUL."""
    end = data.index(b'\0', at)
    return data[at:end].decode('latin-1'), end + 1


class Variable(NamedTuple):
    """A source name, its type index and whether this object defines it."""

    name: str
    type: int
    defined: bool


class Debug:
    """Index the CodeView records and relocations in one object file.

    Look up a decorated name in variables for its Variable record or in section
    for its section number. Each entry in references lists the relocations in
    one section as (symbol, offset, relative). Relative displacements count from
    the end of the field, as in a call.
    """

    def __init__(self, path):
        self.path = path
        data = content(path)
        if data[:4] == b'\0\0\xff\xff':
            fail(f'{path}: compiled with /GL, which keeps no CodeView an object holds')
        count, = struct.unpack_from('<H', data, 2)
        table, symbols = struct.unpack_from('<II', data, 8)
        self.section, self.references = {}, {}
        optional, = struct.unpack_from('<H', data, 16)
        strings = table + 18 * symbols
        names, at = [], 0
        while at < symbols:
            short = data[table + 18 * at:table + 18 * at + 8]
            name = text(data, strings + struct.unpack_from('<I', short, 4)[0])[0] if short[:4] == b'\0\0\0\0' \
                else short.rstrip(b'\0').decode('latin-1')
            # Section 0 usually marks an undefined symbol. For a C common
            # symbol the value here gives its size in bytes.
            value, section = struct.unpack_from('<Ih', data, table + 18 * at + 8)
            names.append((name, section > 0 or section == 0 and value > 0))
            if section > 0 and not name.startswith(('.', '$')):
                self.section.setdefault(name, section)
            auxiliary = data[table + 18 * at + 17]
            names += [(None, False)] * auxiliary
            at += 1 + auxiliary
        self.records, self.variables, self.defined, self.unnamed = {}, {}, {}, {}
        for index in range(count):
            header = 20 + optional + 40 * index
            name = data[header:header + 8].rstrip(b'\0').decode('latin-1')
            size, offset, relocations, = struct.unpack_from('<III', data, header + 16)
            moved, = struct.unpack_from('<H', data, header + 32)
            body = data[offset:offset + size]
            entries = [struct.unpack_from('<IIH', data, relocations + 10 * entry) for entry in range(moved)]
            if name == '.debug$T':
                self.read_types(body)
            elif name == '.debug$S':
                self.read_symbols(body, {at: names[symbol] for at, symbol, _ in entries})
            elif body:
                self.references[index + 1] = [(names[symbol][0], struct.unpack_from('<i', body, at)[0], kind == RELATIVE)
                                              for at, symbol, kind in entries if names[symbol][0] and at + 4 <= len(body)]
        self.built = {}

    def read_types(self, data):
        at, index = 4, 0x1000
        while at + 4 <= len(data):
            length, leaf = struct.unpack_from('<HH', data, at)
            self.records[index] = (leaf, data[at + 4:at + 2 + length])
            if leaf in (CLASS, STRUCTURE, UNION) and not struct.unpack_from('<H', data, at + 6)[0] & FORWARD:
                named = self.name_of(index)
                self.defined.setdefault((leaf == UNION, named), index)
                if named.endswith('::__unnamed'):
                    self.unnamed.setdefault(named[:-len('::__unnamed')], []).append(index)
            at += 2 + length
            index += 1

    def read_symbols(self, data, fixed):
        at = 4
        while at + 8 <= len(data):
            kind, length = struct.unpack_from('<II', data, at)
            # The compiler writes a zero length for the final block, which extends to
            # the end of the section.
            end = at + 8 + length if length else len(data)
            record = at + 8
            while kind == SYMBOLS and record + 4 <= end:
                size, leaf = struct.unpack_from('<HH', data, record)
                # Type index zero marks compiler-generated labels, including those on
                # jump tables.
                if leaf in (LOCAL_DATA, GLOBAL_DATA) and record + 8 in fixed and struct.unpack_from('<I', data, record + 4)[0]:
                    symbol, defined = fixed[record + 8]
                    self.variables[symbol] = Variable(text(data, record + 14)[0], struct.unpack_from('<I', data, record + 4)[0],
                                                      defined)
                record += 2 + size
            at = (end + 3) & ~3

    def name_of(self, index):
        """Return the name of a struct, union or enum from its type record."""
        leaf, body = self.records[index]
        if leaf == ENUM:
            return text(body, 12)[0]
        return text(body, number(body, 8 if leaf == UNION else 16)[1])[0]

    def type(self, index):
        """Resolve a type index to a Scalar, Array or Record."""
        if index not in self.built:
            self.built[index] = self.build(index)
        return self.built[index]

    def size(self, index):
        """Return the size of a type in bytes."""
        return self.type(index).size

    def build(self, index):
        if index < 0x1000:
            if index >> 8:
                return Scalar(4, 'pointer', BASIC.get(index & 0xff, (0, '', 'void'))[2] + ' *')
            if index & 0xff not in BASIC:
                fail(f'{self.path}: a type of the compiler\'s own, {index:#x}, that this does not lay out')
            size, kind, spelled = BASIC[index & 0xff]
            return Scalar(size, kind, spelled)
        leaf, body = self.records[index]
        if leaf == MODIFIER:
            return self.type(struct.unpack_from('<I', body)[0])
        if leaf == POINTER:
            target, attributes = struct.unpack_from('<II', body)
            if (attributes >> 5) & 7 in (MEMBER_DATA, MEMBER_CODE):
                # The inheritance model follows the class index and determines the size
                # of the member pointer.
                inheritance, = struct.unpack_from('<H', body, 12)
                return Scalar(MEMBER_POINTER_SIZES.get(inheritance, 16), 'member', self.spelling(target) + ' member *')
            return Scalar(4, 'pointer', self.spelling(target) + ' *')
        if leaf == ARRAY:
            element, _ = struct.unpack_from('<II', body)
            size, _ = number(body, 8)
            return Array(size, self.type(element))
        if leaf in (CLASS, STRUCTURE, UNION):
            union = leaf == UNION
            _, properties, fields = struct.unpack_from('<HHI', body)
            size, named = number(body, 8 if union else 16)
            name, _ = text(body, named)
            if properties & FORWARD:
                if (union, name) not in self.defined:
                    fail(f'{self.path}: {name} is declared and never defined')
                return self.type(self.defined[union, name])
            record = Record(size, ('union ' if union else 'struct ') + name, [], union)
            # Cache the record first so its members can refer back to it.
            self.built[index] = record
            self.members(name, fields, record)
            return record
        if leaf == ENUM:
            _, _, under, fields = struct.unpack_from('<HHII', body)
            enumerators = {}
            for kind, at, field in self.fields(fields):
                if kind == ENUMERATOR:
                    value, named = number(field, at + 2)
                    enumerators.setdefault(value, text(field, named)[0])
            return Scalar(self.size(under), 'enum', text(body, 12)[0], enumerators)
        fail(f'{self.path}: a type record of leaf {leaf:#x} where a variable\'s type was expected')

    def spelling(self, index):
        """Format a type name for a diagnostic."""
        if index < 0x1000:
            return BASIC.get(index & 0xff, (0, '', 'void'))[2] + (' *' if index >> 8 else '')
        leaf, body = self.records[index]
        if leaf in (MODIFIER, POINTER):
            return self.spelling(struct.unpack_from('<I', body)[0]) + (' *' if leaf == POINTER else '')
        if leaf in (PROCEDURE, MEMBER_FUNCTION):
            return 'function'
        if leaf in (CLASS, STRUCTURE, UNION, ENUM):
            return self.name_of(index)
        return self.type(index).spelled if hasattr(self.type(index), 'spelled') else 'array'

    def fields(self, index):
        """Walk a field list and its continuations.

        Yield the field kind, the offset after its kind and the list bytes.
        """
        leaf, body = self.records[index]
        if leaf != FIELD_LIST:
            fail(f'{self.path}: {index:#x} is no field list')
        at = 0
        while at + 2 <= len(body):
            if body[at] >= 0xf0:
                # The low nibble counts padding bytes up to the next 4-byte boundary.
                count = body[at] & 0x0f
                if not count or at + count > len(body):
                    fail(f'{self.path}: invalid padding {body[at]:#x} at +{at:#x} of field list {index:#x}')
                at += count
                continue
            kind, = struct.unpack_from('<H', body, at)
            at += 2
            if kind == CONTINUED:
                yield from self.fields(struct.unpack_from('<I', body, at + 2)[0])
                at += 6
                continue
            yield kind, at, body
            if kind in (DATA_MEMBER, ENUMERATOR):
                at = text(body, number(body, at + (6 if kind == DATA_MEMBER else 2))[1])[1]
            elif kind == BASE_CLASS:
                at = number(body, at + 6)[1]
            elif kind in (VIRTUAL_BASE, INDIRECT_BASE):
                at = number(body, number(body, at + 10)[1])[1]
            elif kind == VIRTUAL_TABLE:
                at += 6
            elif kind in (STATIC_MEMBER, METHODS, NESTED_TYPE):
                at = text(body, at + 6)[1]
            elif kind == METHOD:
                attributes, = struct.unpack_from('<H', body, at)
                # The extra four bytes give the vtable slot.
                at = text(body, at + (10 if (attributes >> 2) & 7 in INTRODUCING_VIRTUAL_METHODS else 6))[1]
            else:
                fail(f'{self.path}: a field of leaf {kind:#x}, which this does not read')

    def members(self, name, index, record):
        """Fill record.members in initializer order.

        CodeView lists the fields of an anonymous struct or union alongside
        the enclosing type's fields. Use the separate ::__unnamed record
        to group those fields back into a single unnamed member.
        """
        listed = []
        for kind, at, body in self.fields(index):
            if kind == DATA_MEMBER:
                kind_of, = struct.unpack_from('<I', body, at + 2)
                offset, named = number(body, at + 6)
                listed.append((offset, text(body, named)[0], kind_of))
            elif kind == BASE_CLASS:
                listed.append((number(body, at + 6)[0], '', struct.unpack_from('<I', body, at + 2)[0]))
        anonymous, at = self.anonymous(name, listed), 0
        while at < len(listed):
            offset, member, kind_of = listed[at]
            if at in anonymous:
                length, base, inner = anonymous[at]
                record.members.append(Member(base, '', self.type(inner)))
                at += length
                continue
            leaf = self.records.get(kind_of, (0,))[0]
            if leaf == BITFIELD:
                under, width, bit = struct.unpack_from('<IBB', self.records[kind_of][1])
                record.members.append(Member(offset, member, self.type(under), bit, width))
            else:
                record.members.append(Member(offset, member, self.type(kind_of)))
            at += 1

    def anonymous(self, name, listed):
        """Index anonymous members by their first field in listed. Store the
        field count, byte offset in the enclosing type and type index.
        """
        names = [member for _, member, _ in listed]
        runs = {}
        for index in self.unnamed.get(name, []):
            body = self.records[index][1]
            own = [(number(field, at + 6)[0], text(field, number(field, at + 6)[1])[0],
                    struct.unpack_from('<I', field, at + 2)[0])
                   for kind, at, field in self.fields(struct.unpack_from('<I', body, 4)[0]) if kind == DATA_MEMBER]
            if not own or own[0][1] not in names:
                continue
            start = names.index(own[0][1])
            base = listed[start][0] - own[0][0]
            # When an anonymous union and its first member start together,
            # the longer run belongs to the enclosing type.
            if [(at - base, member, kind) for at, member, kind in listed[start:start + len(own)]] == own \
                    and len(own) > runs.get(start, (0,))[0]:
                runs[start] = (len(own), base, index)
        return runs
