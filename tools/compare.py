"""Compare rebuilt code and data with the original Xbox executable.

Compare bytes outside linker fixups directly. For each fixup, compare the
target and its offset from the referenced symbol. A compiler listing pins
down the base symbol even for a pointer one past the end of an array.
"""

import bisect
import struct
from typing import NamedTuple

import listing
from config import fail, hexa
from image import MADE, THREAD_DATA, spelled
from probes import names
from things import literal_size
from x86 import operand

# Page-aligned values can also be sizes or masks.
ROUND = 0x1000


class Hold(NamedTuple):
    """A proposed mapping from a linked address to a location in the game."""

    address: int
    start: int


class Comparison:
    """Track references while comparing the two executables.

    References to anonymous data can pin down its original location.
    Each candidate location gets a separate comparison. A caller can
    match only if its references agree on the location and the data
    matches there."""

    def __init__(self, things, game, probed, listed=None):
        if listed is not None and not listed:
            fail('the listings identify no operands')
        self.things, self.image, self.built = things, things.image, things.built
        self.game, self.probed, self.listed = game, probed, listed or {}
        self.names_of = {}
        # holds[address][start] lists callers that require this mapping.
        # needs indexes the references in the opposite direction.
        self.symbol_at, self.holds, self.reasons, self.needs, self.queue = {}, {}, {}, {}, []
        # literals[start] holds the sizes of the literals that references place there.
        self.literals, self.statics = {}, {}
        # spoken[address] holds the listing's names for a place the map omits.
        self.spoken = {}
        # The image builder clears the two template addresses that start the TLS directory.
        thread, _ = self.image.directories[THREAD_DATA]
        self.cleared = {thread, thread + 4} if thread else set()
        # Break cycles in trial comparisons.
        self.trying = set()
        self.extents, self.held_at = [], {}
        # compared[hold] counts the bytes checked at an inferred location.
        self.compared = {}

    def game_target(self, field, absolute):
        """Decode an absolute address or a displacement from the end of the field."""
        word, = struct.unpack('<I', self.game.read(field, 4))
        return word if absolute else (field + 4 + word) & 0xffffffff

    def compare(self, thing, start, who):
        """Record dependencies for the caller. Return the first difference or None."""
        ours = self.built.read(thing.address, thing.size)
        theirs = self.game.read(start, thing.size)
        section = self.game.section_of(start)
        if theirs is None and ours is not None and thing.symbol is None and not thing.code and section and \
                not any(ours[section.start + section.size - start:]):
            # Ignore zero padding past the end of the original section.
            thing = thing._replace(size=section.start + section.size - start)
            ours, theirs = ours[:thing.size], self.game.read(start, thing.size)
        if ours is None:
            return f'the executable holds no {thing.size} bytes of it'
        if theirs is None:
            return f'the game holds no {thing.size} bytes at {hexa(start)}'
        fields = self.image.fields_in(thing.address, thing.address + thing.size)
        filled = bytearray(thing.size)
        for field in fields:
            filled[field - thing.address:field - thing.address + 4] = b'\1\1\1\1'
        for at in range(thing.size):
            if not filled[at] and ours[at] != theirs[at]:
                return f'the byte at +{at:#x} is not the game\'s'
        for field in fields:
            at = field - thing.address
            if at + 4 > thing.size:
                return f'a field at +{at:#x} runs past its end'
            said = self.field(thing, field, start, who)
            if said:
                return f'the field at +{at:#x} {said}'
        return self.numbered(thing, ours, filled) if thing.code else None

    def field(self, thing, field, start, who):
        """Check a four-byte fixup against the corresponding field in the game."""
        game_field = start + field - thing.address
        absolute = self.image.fields[field]
        if field in self.cleared and self.built.read(field, 4) == b'\0\0\0\0':
            return None if self.game.read(game_field, 4) == b'\0\0\0\0' else 'holds 0, and the game\'s does not'
        target, theirs = self.things.target(field), self.game_target(game_field, absolute)
        operand = self.listed.get(field)
        local = thing.address <= target < thing.address + thing.size
        if operand:
            try:
                base = listing.resolve(self.things, target, operand, field)
            except ValueError as error:
                return str(error)
            if not local or self.things.place(operand[0]) is not None:
                return self.named(operand, base, theirs, who)
        if local:
            # Local jumps and jump tables keep their offsets within this function.
            if theirs - start != target - thing.address:
                return f'names +{target - thing.address:#x} of itself, and the game\'s {hexa(theirs)}'
            return None
        holder = self.things.holder(target)
        if holder is None:
            if self.image.section_of(target) is None:
                return f'names {hexa(target)}, which no section of ours holds'
            return None if self.outside(thing, target, theirs, True) else self.hold(None, target, theirs, who)
        said = self.inside(holder, target, theirs)
        if said is None or self.outside(thing, target, theirs, False):
            return None
        if said is False:
            return self.hold(holder.symbol, holder.address, theirs - (target - holder.address), who)
        return said

    def named(self, operand, address, theirs, who):
        """Compare the listed base and signed addend with the original target."""
        name, distance = operand
        place = self.things.place(name)
        if place is not None and place + distance != theirs:
            return f'names {spelled(name)}{distance:+#x}, expected {hexa(place + distance)}, found {hexa(theirs)}'
        if not any(placed.symbol == name for placed in self.things.at.get(address, ())):
            # The map can omit function-local statics.
            self.spoken.setdefault(address, set()).add(name)
            return self.hold(None, address, theirs - distance, who)
        said = None if place is not None else self.inside(self.things.thing(address, name), address + distance, theirs)
        return self.hold(name, address, theirs - distance, who) if said is False else said

    def inside(self, holder, target, theirs):
        """Check the offset within a named object or the bytes of a literal.
        Return None on success, a diagnostic on failure, or False to queue
        a separate comparison of a compiler-generated object."""
        symbol, distance = holder.symbol, target - holder.address
        place = self.things.place(symbol)
        if place is not None:
            if place + distance == theirs:
                return None
            return f'names {spelled(symbol)}+{distance:#x}, which is {hexa(place + distance)} in the game, and the game\'s {hexa(theirs)}'
        if literal_size(symbol) or symbol in self.things.texts:
            held = self.built.read(holder.address, holder.size)
            if held is None or held != self.game.read(theirs - distance, holder.size):
                # The compiler's name for a literal spells out its text.
                return f'names +{distance:#x} of our literal at {hexa(holder.address)}, ' \
                       f'whose bytes the game\'s {hexa(theirs)} doesn\'t hold'
            self.literals.setdefault(theirs - distance, set()).add(holder.size)
            return None
        if not MADE.match(symbol):
            return f'names {spelled(symbol)}, which symbols.txt doesn\'t place'
        return False

    def names(self, symbol):
        """Cache the probe references of a function and its callees."""
        if symbol not in self.names_of:
            self.names_of[symbol] = names(self.probed, symbol)
        return self.names_of[symbol]

    def called(self, address, start):
        """Return the compiler's names for a place the map omits, and the
        names to search for its siblings. The listings name the operand of
        each reference. Without one, take the names missing from the map in
        the probes of the functions that refer to the place."""
        if address in self.spoken:
            return self.spoken[address], set().union(*self.spoken.values())
        found = set()
        for who in self.holds[address][start]:
            place = self.things.ours(who) if isinstance(who, str) else None
            for placed in self.things.at.get(place, ()):
                found.update(name for name in self.names(placed.symbol)
                             if name not in self.things.named and not name.startswith('$') and not MADE.match(name))
        return found, found

    def outside(self, thing, target, theirs, end):
        """Check a reference outside a named array against the compiler probes.

        A loop bound can point just past the array. A one-based index can
        put the base one element before it. If the target has no symbol
        and could be a static, require the exact end or a probed offset."""
        if not thing.code or thing.symbol is None:
            return False
        section = self.image.section_of(target)
        for symbol, distances in self.names(thing.symbol).items():
            address, place = self.things.ours(symbol), self.things.place(symbol)
            if not isinstance(address, int) or place is None or place - address != theirs - target or \
                    self.image.section_of(address) is not section or self.image.in_code(address):
                continue
            size, distance = self.things.thing(address, symbol).size, target - address
            element = self.probed.elements.get(symbol, size)
            if distance in distances or (distance == size if end else
                                         size <= distance <= size + element or -element <= distance < 0):
                return True
        return False

    def numbered(self, thing, ours, filled):
        """Look for embedded data addresses in operands without fixups."""
        for at in range(1, len(ours) - 3):
            value, = struct.unpack_from('<I', ours, at)
            if value in self.things.data and value % ROUND and not any(filled[at:at + 4]) and operand(ours, at):
                return f'+{at:#x} holds {hexa(value)}, the game\'s {self.things.row_at[value]}, as a number'
        return None

    def hold(self, symbol, address, start, who):
        """Queue a comparison at start and record its caller. Trial comparisons
        (who is None) follow references immediately without committing to a location."""
        if who is None:
            if address in self.trying:
                return None
            self.trying.add(address)
            said = self.compare(self.things.thing(address, symbol), start, None)
            self.trying.discard(address)
            return said and f'names {hexa(address)}, which isn\'t the game\'s {hexa(start)}'
        self.symbol_at.setdefault(address, symbol)
        self.holds.setdefault(address, {}).setdefault(start, []).append(who)
        self.needs.setdefault(who, set()).add(address)
        if Hold(address, start) not in self.reasons:
            self.reasons[Hold(address, start)] = None
            self.queue.append(Hold(address, start))
        return None

    def settle(self):
        """Compare each candidate location, following any new references."""
        rows = sorted(self.things.row_at)
        while self.queue:
            held = self.queue.pop()
            thing = self.things.thing(held.address, self.symbol_at[held.address])
            if self.symbol_at[held.address] is None:
                # Zero padding can extend into the next row of the original.
                index = bisect.bisect_right(rows, held.start)
                room = rows[index] - held.start if index < len(rows) else thing.size
                if room < thing.size and not (self.built.read(thing.address + room, thing.size - room) or b'x').strip(b'\0'):
                    thing = thing._replace(size=room)
            self.compared[held] = thing.size
            self.reasons[held] = self.compare(thing, held.start, held)

    def places(self, start, size):
        """Check whether a reference puts these bytes of the game in the build:
        a literal of this size, or an unnamed object that holds at least as
        many."""
        if size in self.literals.get(start, ()):
            return True
        return any(self.symbol_at[address] is None and self.compared.get(Hold(address, start), 0) >= size and
                   not self.failure(Hold(address, start)) for address in self.held_at.get(start, ()))

    def name(self, address):
        """Use the linked address when the map has no name for it."""
        symbol = self.symbol_at.get(address)
        return spelled(symbol) if symbol else f'our {hexa(address)}'

    def ended(self, address, start):
        """Check for a pointer one past an anonymous object in both images."""
        if self.symbol_at[address] is not None:
            return False
        for other, starts in self.holds.items():
            if other < address and len(starts) == 1 and self.symbol_at[other] is None:
                if other + self.things.thing(other, None).size == address and next(iter(starts)) - other == start - address:
                    return True
        return False

    def settled(self, ended):
        """Index named and inferred locations by their address in the game."""
        self.extents = sorted((row.address, row.address + max(thing.size, 1), row) for row, thing in ended)
        self.held_at = {}
        for address, starts in self.holds.items():
            for start in starts:
                if not self.ended(address, start):
                    self.held_at.setdefault(start, []).append(address)

    def row_holding(self, start):
        """Return the row containing start, or None."""
        index = bisect.bisect_right(self.extents, (start, 1 << 32)) - 1
        if index >= 0 and start < self.extents[index][1]:
            return self.extents[index][2]
        return None

    def failure(self, who, seen=None):
        """Check the comparison and its dependencies. An anonymous object must
        map to one location, distinct from every other object."""
        seen = set() if seen is None else seen
        if who in seen:
            return None
        seen.add(who)
        if self.reasons.get(who):
            return self.reasons[who]
        for address in sorted(self.needs.get(who, ())):
            name = self.name(address)
            starts = [start for start in sorted(self.holds[address]) if not self.ended(address, start)]
            if len(starts) > 1:
                return f'it names {name}, which the game has at ' + ' and '.join(hexa(start) for start in starts)
            for start in starts:
                row = self.row_holding(start)
                if row and address not in (self.things.ours(row.name), self.statics.get(row.name)):
                    return f'it names {name}, and the game has {row.name}+{start - row.address:#x} there, {hexa(start)}'
                others = [other for other in self.held_at[start] if other != address]
                if others:
                    return f'it names {name}, which the game has at {hexa(start)}, where it has {self.name(others[0])} too'
                said = self.failure(Hold(address, start), seen)
                if said:
                    return f'it names {name}, which the game has at {hexa(start)}, where {said}'
        return None
