"""Identify the functions and data to compare with the original XBE.

A function ends at the next symbol or the end of the code range, before
any trailing int3 padding. For data, use the size from the type, symbol
or object kind when available. Otherwise stop at the next symbol or
reference target, as for an unnamed object.

Assembly strings use the macro name as their symbol and include the
terminating zero in their size. symbols.txt maps names to addresses in
the original executable.
"""

import bisect
import re
import struct
from typing import NamedTuple

from image import MADE, spelled

INT3 = 0xcc
LITERAL = re.compile(r'\?\?_C@_[01]([0-9]|[A-P]+@)')
CONSTANT = re.compile(r'__(?:real|xmm)@([0-9a-f]+)(?:\$(?:DSOUND|ADX))?$')
TABLE = re.compile(r'\?\?_7')
# A function's static: ?name@?1??function@@signature@4type. The guard of
# its initializer is $S and a number, of type 4IA.
LOCAL = re.compile(r'\?([$\w]+)@\?(?:[0-9]|[A-P]+@)\?\?(.+)')
# Start and end symbols for each pointer table that LINK gathers across objects.
GATHERED = {'__xc_a': '__xc_z', '__xi_a': '__xi_z', '__xp_a': '__xp_z', '__xt_a': '__xt_z'}


def literal_size(symbol):
    """Decode the byte count of a literal or constant, or return None.

    After _0 or _1, a single digit encodes the string size in bytes minus one.
    The longer form encodes the full byte count in hex, using A through P for
    the digits and @ as the terminator.
    """
    found = LITERAL.match(symbol)
    if found:
        digits = found[1]
        if digits.isdigit():
            return int(digits) + 1
        return int(''.join('0123456789abcdef'[ord(digit) - ord('A')] for digit in digits[:-1]), 16)
    found = CONSTANT.match(symbol)
    return len(found[1]) // 2 if found else None


def names_local(name, symbols, others):
    """Check whether one of the compiler's symbols for a place has this
    source name. A row can use the decorated name or the static's own name.
    A guard takes the name of its function, or of one of the function's
    statics among others, followed by _guard."""
    for symbol in symbols:
        if name in (symbol, spelled(symbol)):
            return True
        found = LOCAL.fullmatch(symbol)
        if not found:
            continue
        static, scope = found.groups()
        if static == name:
            return True
        if re.fullmatch(r'\$S[0-9]+', static) and scope.endswith('@4IA') and name.endswith('_guard'):
            stems = {'::'.join(reversed(scope.split('@@')[0].split('@')))}
            for other in map(LOCAL.fullmatch, others):
                if other and other[2].startswith(scope[:-3]):
                    stems.add(other[1])
            if name[:-len('_guard')] in stems:
                return True
    return False


class Thing(NamedTuple):
    """One range to compare. An unnamed range has symbol set to None."""

    address: int
    symbol: object
    size: int
    code: bool


class Built(NamedTuple):
    """Read the XBE at PE addresses by adding the image builder's offset."""

    xbe: object
    moved: int

    def read(self, address, size):
        return self.xbe.read(address + self.moved, size)

    def section_of(self, address):
        return self.xbe.section_of(address + self.moved)


class Things:
    """Index symbols, references and sizes for the comparison.

    For the original XBE, look up a name from symbols.txt in placed or find the
    first name at an address in row_at. For the rebuilt image, look up either a
    source name or a decorated name in named. Use at to list all symbols at a
    rebuilt address.

    Reference targets bound unnamed objects. The data index holds original
    addresses for data symbols found in the build. Probes supply variable sizes.
    Look up assembly string sizes by symbol in texts.
    """

    def __init__(self, image, built, sizes, table, texts=None):
        self.image, self.built, self.sizes, self.texts = image, built, sizes, dict(texts or {})
        self.placed = {row.name: row.address for row in table}
        self.row_at = {}
        for row in table:
            self.row_at.setdefault(row.address, row.name)
        self.named, self.at = {}, {}
        for placed in image.symbols:
            # The first assembly text is also an /ORDER key in the default
            # build. It has the i386 C prefix in the map.
            if placed.symbol.startswith('_') and placed.symbol[1:] in self.texts:
                self.texts[placed.symbol] = self.texts[placed.symbol[1:]]
            for name in {placed.symbol, spelled(placed.symbol)}:
                self.named.setdefault(name, set()).add(placed.address)
            self.at.setdefault(placed.address, []).append(placed)
        self.targets = sorted({self.target(field) for field, absolute in image.fields.items()
                               if absolute and built.read(field, 4) not in (None, b'\0\0\0\0')})
        self.things = {}
        self.data = {row.address for row in table if isinstance(self.ours(row.name), int) and
                     not any(placed.function for placed in self.at[self.ours(row.name)])}
        # Keep the outer object when another symbol falls inside its
        # declared size.
        self.outer = [(placed.address, placed.symbol) for placed in image.symbols
                      if not placed.function and sizes.get(placed.symbol, 0) >
                      (image.next_symbol(placed.address) or 1 << 32) - placed.address]

    def place(self, symbol):
        """Find the original address by either name, or return None."""
        address = self.placed.get(symbol)
        return address if address is not None else self.placed.get(spelled(symbol))

    def ours(self, name):
        """Look up name in the rebuilt map.

        Return the address, None for a missing name, or a diagnostic if
        the same name refers to more than one address.
        """
        found = self.named.get(name, set())
        if len(found) > 1:
            return f'the map names it at {len(found)} places'
        return next(iter(found), None)

    def target(self, field):
        """Resolve a fixup to a PE address.

        Undo the XBE rebase for absolute addresses. Relative offsets count
        from the end of the four-byte field.
        """
        word, = struct.unpack('<I', self.built.read(field, 4))
        return (word - self.built.moved) & 0xffffffff if self.image.fields[field] else (field + 4 + word) & 0xffffffff

    def thing(self, address, symbol):
        """Find the extent of a symbol or unnamed range starting at address."""
        key = (address, symbol)
        if key not in self.things:
            following = self.image.next_symbol(address) or address + 4
            if symbol is not None and self.image.in_code(address) and \
                    any(placed.function for placed in self.at.get(address, ()) if placed.symbol == symbol):
                end = min(following, self.image.code_end(address))
                if MADE.match(symbol):
                    # Stop at the next fixup target. An unwind funclet, for
                    # example, can follow an exception handler.
                    index = bisect.bisect_right(self.targets, address)
                    end = min(end, self.targets[index]) if index < len(self.targets) else end
                held = self.built.read(address, end - address) or b''
                self.things[key] = Thing(address, symbol, len(held.rstrip(bytes([INT3]))), True)
            else:
                size = symbol and (self.sizes.get(symbol) or literal_size(symbol) or self.texts.get(symbol) or
                                   self.made_size(symbol, address))
                if symbol and spelled(symbol) in GATHERED:
                    end = self.ours(GATHERED[spelled(symbol)])
                    size = end - address if isinstance(end, int) else size
                if not size:
                    index = bisect.bisect_right(self.targets, address)
                    section = self.image.section_of(address)
                    size = min(following, self.targets[index] if index < len(self.targets) else following,
                               section.start + section.size if section else following) - address
                self.things[key] = Thing(address, symbol, size, self.image.in_code(address))
        return self.things[key]

    def made_size(self, symbol, address):
        """Infer the byte size of a generated symbol, or return None.

        A vtable spans consecutive fixups. A type descriptor has two 32-bit
        words followed by a NUL-terminated name. A catchable type uses seven
        words. Its list stores a count followed by one word per type. A throw
        descriptor uses four words and an import slot uses one.
        """
        if TABLE.match(symbol):
            size = 4
            while address + size in self.image.fields and address + size < (self.image.next_symbol(address) or address):
                size += 4
            return size
        if symbol.startswith('??_R0'):
            name = self.built.read(address + 8, 256) or b''
            return 8 + name.index(b'\0') + 1 if b'\0' in name else None
        found = re.match(r'__(CTA|CT|TI)([0-9]*)', symbol)
        if found:
            return {'CT': 0x1c, 'TI': 0x10}.get(found[1]) or 4 + 4 * int(found[2] or 0)
        return 4 if symbol.startswith('__imp_') else None

    def holder(self, address):
        """Return the object containing address, or None.

        Prefer a symbol listed in symbols.txt when names share an address.
        A label can fall inside a larger object, so check enclosing objects
        if the closest symbol ends too soon.
        """
        index = self.image.start_index(address)
        if index < 0:
            return None
        start = self.image.starts[index]
        for placed in sorted(self.at[start], key=lambda placed: self.place(placed.symbol) is None):
            thing = self.thing(start, placed.symbol)
            if address < start + max(thing.size, 1):
                return thing
        for start, symbol in self.outer:
            thing = self.thing(start, symbol)
            if start <= address < start + thing.size:
                return thing
        return None
