"""Update the build addresses of local and pool blocks in layout.txt.

    python3 tools/placements.py BUILD GAME

These blocks have no symbol. Their addresses in GAME stay fixed across
builds, so a reference from a verified function or data object tells us
where to find the same block in BUILD. Follow references inside each
block to find the rest.

Use the listing's symbol and subtract the operand's offset. A pointer
one past the end of a table still refers to that table, even if another
block starts there.

Leave layout.txt untouched if a block has no references or if two
references give different build addresses.
"""

import bisect
import re
import struct
import sys
from pathlib import Path
from typing import NamedTuple

import listing
import probes
from config import CONFIG, content, fail, hexa, macros, save, splits, symbols
from image import Image, spelled
from things import Built, Things
from xbe import Xbe

ROW = re.compile(r'(?m)^(local|pool) (0x[0-9a-f]{8}) (0x[0-9a-f]{8}) ([0-9]+)$')


class Span(NamedTuple):
    source: int
    start: int
    size: int


def named_spans(things, table, locals_):
    """Place each named object once, including public aliases. The map
    omits function statics, which have explicit local placements."""
    for row in table:
        at = things.ours(row.name)
        if at is None:
            if row.address not in locals_:
                fail(f'{row.name}: missing local placement at {hexa(row.address)}')
            continue
        if not isinstance(at, int):
            fail(f'{row.name}: {at}')
        symbol = min((not p.function, p.symbol) for p in things.at[at]
                     if row.name in (p.symbol, spelled(p.symbol)))[1]
        yield Span(at, row.address, things.thing(at, symbol).size)


def found(things, placed, blocks, listed, game):
    """Map block addresses in the game to addresses in the rebuilt image.

    blocks gives the size at each game address. Start with the known spans
    in placed. For each operand, listed gives its symbol and offset.
    """
    starts, sources, pending = sorted(blocks), {}, list(placed)
    while pending:
        source, start, size = pending.pop()
        for field in things.image.fields_in(source, source + size):
            _, distance = listed.get(field) or (None, 0)
            at = start + field - source
            word, = struct.unpack('<I', game.read(at, 4))
            target = (word if things.image.fields[field] else (at + 4 + word) & 0xffffffff) - distance
            index = bisect.bisect_right(starts, target) - 1
            if index < 0 or target >= starts[index] + blocks[starts[index]]:
                continue
            block = starts[index]
            ours = things.target(field) - distance - (target - block)
            if block not in sources:
                sources[block] = ours
                pending.append(Span(ours, block, blocks[block]))
            elif sources[block] != ours:
                fail(f'{hexa(block)}: our build has it at {hexa(sources[block])} and at {hexa(ours)}')
    return sources


def main():
    if len(sys.argv) != 3:
        fail(__doc__.split('\n\n')[1].strip())
    directory, game = Path(sys.argv[1]), Xbe(sys.argv[2])
    image = Image(directory / 'default.exe', directory / 'default.map')
    built = Xbe(directory / 'default.xbe')
    moved = built.sections[0].start - image.sections[0].start
    sources, table = splits(), symbols()
    sizes = probes.read(directory.parent / 'probe', sources).sizes
    texts = {row.name: row.length + 1 for row in macros() if row.source.endswith('.asm') and row.kind == 'text'}
    things = Things(image, Built(built, moved), sizes, table, texts)
    path = CONFIG / 'layout.txt'
    text = content(path).decode()
    blocks = {int(row[3], 16): int(row[4]) for row in ROW.finditer(text)}
    listed = listing.read(directory / 'obj', image, sources)
    ours = found(things, named_spans(things, table, blocks), blocks, listed, game)
    lost = blocks.keys() - ours.keys()
    if lost:
        fail(f'{hexa(min(lost))}: nothing refers to it, nor to {len(lost) - 1} others')
    said = ROW.sub(lambda row: f'{row[1]} {hexa(ours[int(row[3], 16)] + moved)} {row[3]} {row[4]}', text)
    save(path, said.encode())
    changed = sum(a != b for a, b in zip(text.splitlines(), said.splitlines()))
    print(f'placements: {changed} of {len(blocks)} blocks moved')


if __name__ == '__main__':
    main()
