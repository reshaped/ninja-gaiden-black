"""Compare the functions and data in the rebuilt XBE with the disc.

    python3 tools/verify.py [--listings DIRECTORY] [--direct] IMAGE MAP XBE GAME PROBES

The map locates definitions in the linked PE. Compiler probes supply their types
and references. With --listings, check the operands named by the compiler. Use
--direct to account for symbols renamed during the direct link.

Print each verdict and the totals. Any difference or missing definition returns
a nonzero status. See TOOLCHAIN.md for the comparison rules.
"""

import argparse
import bisect
import sys

import imagebld
import listing
import probes
from compare import Comparison, Hold
from config import disc_ranges, fail, hexa, macros, ours, splits, symbols
from gathered import gathered
from image import MADE, Image, spelled
from inserted import inserted
from layout import follows, kept
from setup import released
from things import GATHERED, Built, Things, names_local
from xbe import Xbe


class Proof:
    """Compare named symbols, source ranges and literals with the original XBE."""

    def __init__(self, image, built, game, table, texts, split, probed, own=frozenset(), listed=None):
        self.image, self.built, self.game = image, built, game
        self.table, self.text_rows, self.split, self.own = table, texts, split, own
        # MASM gives each string a symbol. Count its terminating byte.
        assembled = {text.name: text.length + 1 for text in texts if text.source.endswith('.asm') and text.kind == 'text'}
        self.things = Things(image, built, probed.sizes, table, assembled)
        self.comparison = Comparison(self.things, game, probed, listed)

    def verdicts(self):
        """Return each report line and its pass or fail result."""
        things, comparison = self.things, self.comparison
        reasons = comparison.reasons
        folded = {}
        for row in self.table:
            folded.setdefault(row.address, []).append(row.name)
        judged, ended, statics = [], [], []
        for row in self.table:
            address = things.ours(row.name)
            if address is None:
                # After checking the named rows, follow references to locate statics
                # missing from the link map.
                statics.append(row)
                continue
            if not isinstance(address, int):
                reasons[row.name] = address
                judged.append((row, False))
                continue
            # Prefer the function when a MASM label shares its address.
            named = sorted((not placed.function, placed.symbol) for placed in things.at.get(address, [])
                           if row.name in (placed.symbol, spelled(placed.symbol)))
            thing = things.thing(address, named[0][1])
            judged.append((row, False))
            table = GATHERED.get(spelled(thing.symbol))
            if table and table in things.placed:
                reasons[row.name] = gathered(comparison, thing, row.address, things.placed[table], row.name)
                continue
            said = comparison.compare(thing, row.address, row.name) or kept(self.built, self.game, thing, row.address)
            others = {things.ours(name) for name in folded[row.address]} - {None}
            if not said and len(others) > 1:
                said = 'the game folded it with ' + ', '.join(n for n in folded[row.address] if n != row.name) + \
                    ', and ours stands apart'
            reasons[row.name] = said
            ended.append((row, thing))
        comparison.settle()
        for row in statics:
            held = [address for address, starts in comparison.holds.items() if row.address in starts]
            judged.append((row, len(held) != 1))
            if len(held) == 1:
                comparison.statics[row.name] = held[0]
                thing = things.thing(held[0], row.name)
                reasons[row.name] = comparison.compare(thing, row.address, row.name) or \
                    kept(self.built, self.game, thing, row.address) or self.unnamed(row, held[0])
                ended.append((row, thing))
        comparison.settle()
        comparison.settled(ended)
        # A supplemental range is a known address too. The bytes before it must be zeros.
        starts = sorted(set(things.row_at) | set(comparison.held_at) | set(comparison.literals) |
                        {found.start for found in disc_ranges()})
        for row, thing in ended:
            reasons[row.name] = reasons[row.name] or follows(things, self.game, thing, row.address, starts)
        lines = []
        for row, absent in judged:
            where = f'{row.name} at {hexa(row.address)}'
            said = None if absent else comparison.failure(row.name)
            lines.append((f'ABSENT {where}', False) if absent else
                         (f'DIFFER {where}: {said}', False) if said else (f'MATCH  {where}', True))
        lines += self.texts()
        for held in [who for who in reasons if isinstance(who, Hold)]:
            said = comparison.failure(held)
            lines.append((f'DIFFER {comparison.name(held.address)} at {hexa(held.start)}: {said}', False) if said else
                         (f'MATCH  {comparison.name(held.address)} at {hexa(held.start)}', True))
        return lines + self.unplaced() + self.ranges() + inserted(things, self.game)

    def unnamed(self, row, address):
        """A reference gives a row that the map omits its place. Require
        the compiler's name for that place to be the row's as well."""
        symbol = self.comparison.symbol_at.get(address)
        if symbol is not None:
            return f'the map omits it, and names its place, our {hexa(address)}, {spelled(symbol)}'
        symbols, others = self.comparison.called(address, row.address)
        if names_local(row.name, symbols, others):
            return None
        said = ', '.join(sorted(symbols)) or 'nothing'
        return f'the map omits it, and the compiler calls its place, our {hexa(address)}, {said}'

    def unplaced(self):
        """Find definitions missing from the symbol table. Exclude compiler
        symbols, project additions, assembly strings and the TLS template."""
        # An inserted file can occupy the discarded TLS template's addresses.
        # Identify the template in the PE before looking up a loaded address.
        tls = next((s for s in self.image.sections if s.name == '.tls'), None)
        lines = [(f'DIFFER {spelled(placed.symbol)} at our {hexa(placed.address)}: symbols.txt doesn\'t place it', False)
                 for placed in self.image.symbols if not MADE.match(placed.symbol) and
                 self.things.place(placed.symbol) is None and spelled(placed.symbol) not in self.own and
                 placed.symbol not in self.own and placed.symbol not in self.things.texts and
                 not (tls and tls.start <= placed.address < tls.start + tls.size) and
                 self.built.section_of(placed.address) is not None]
        if not self.table:
            lines.append(('DIFFER config/symbols.txt: it places nothing', False))
        return lines

    def ranges(self):
        """Check that each source range fits its declared section."""
        lines = []
        for source, ranges in self.split.items():
            for range_ in ranges:
                section = self.game.section_of(range_.start)
                if section is None or section.name != range_.section:
                    lines.append((f'DIFFER {source} at {hexa(range_.start)}: splits.txt says {range_.section}, and the '
                                  f'game has {section.name if section else "no section"} there', False))
                elif not range_.start < range_.end <= section.start + section.size:
                    lines.append((f'DIFFER {source} at {hexa(range_.start)}: invalid end {hexa(range_.end)} '
                                  f'for section {section.name}', False))
        return lines

    def texts(self):
        """Check literals outside named data. A reference has to place the
        string's bytes at its address, which also compares them. MASM strings
        have to match by name."""
        things = self.things
        data = []
        for row in self.table:
            address = things.ours(row.name)
            if isinstance(address, int) and not any(placed.function for placed in things.at.get(address, ())):
                data.append((row.address, row.address + things.thing(address, things.at[address][0].symbol).size))
        data.sort()
        lines = []
        for text in self.text_rows:
            if text.kind in ('number', 'words'):
                continue
            index = bisect.bisect_right(data, (text.address, 1 << 32)) - 1
            if index >= 0 and data[index][0] <= text.address < data[index][1]:
                continue
            unit = 2 if text.kind == 'wide' else 1
            held = self.game.read(text.address, text.length + unit)
            where = f'{text.name} of {text.source} at {hexa(text.address)}'
            if held is None or len(held) != text.length + unit:
                lines.append((f'ABSENT {where}: string outside the original image', False))
                continue
            if text.name in things.texts:
                address = things.ours(text.name)
                ours = self.built.read(address, text.length + unit) if isinstance(address, int) else None
                lines.append((f'MATCH  {where}', True) if ours == held else
                             (f'ABSENT {where}: no symbol of its name holds its bytes', False))
                continue
            lines.append((f'MATCH  {where}', True) if self.comparison.places(text.address, len(held)) else
                         (f'ABSENT {where}: no reference places its bytes there', False))
        return lines


def main():
    parser = argparse.ArgumentParser(usage=__doc__.split('\n\n')[1].strip())
    parser.add_argument('--listings')
    parser.add_argument('--direct', action='store_true', help='apply the direct link’s COFF name changes to the listings')
    for name in ('image', 'map', 'xbe', 'game', 'probes'):
        parser.add_argument(name)
    arguments = parser.parse_args()
    image, built, game = Image(arguments.image, arguments.map), Xbe(arguments.xbe), Xbe(arguments.game)
    released(game.data, arguments.game)
    moved = built.sections[0].start - image.sections[0].start
    split = splits()
    listed = None
    if arguments.listings:
        renamed = None
        if arguments.direct:
            from sdkorder import renamed
        listed = listing.read(arguments.listings, image, split, renamed)
        coverage = listing.coverage(image, listed)
        coded = sum(1 for field in image.fields if image.in_code(field))
        print(f'verify: the listings name {len(listed):,} of the {coded:,} code fields ({coverage})', file=sys.stderr)
    table = symbols()
    if arguments.direct:
        from segments import with_aliases
        table = list(with_aliases(table))
    proof = Proof(image, Built(built, moved), game, table, macros(), split,
                  probes.read(arguments.probes, split), ours(), listed)
    # LINK's native CodeView record follows the final CRT scope table.
    # The map omits its name. Use the debug directory's RVA to end the table.
    if arguments.direct and image.directories[imagebld.IMAGE_DIRECTORY_ENTRY_DEBUG][0]:
        if codeview := imagebld.codeview(image, 0):
            bisect.insort(proof.things.targets, codeview)
    lines = proof.verdicts()
    for line, _ in lines:
        print(line)
    matched = sum(1 for _, matches in lines if matches)
    print(f'{matched} of {len(lines)} match')
    return 0 if matched == len(lines) else 1


if __name__ == '__main__':
    sys.exit(main())
