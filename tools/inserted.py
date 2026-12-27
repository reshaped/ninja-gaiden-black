"""Check the sections added by the Xbox image builder.

Embedded files must match the original bytes. The first eight bytes of .XTLID
hold two 32-bit words. Each subsequent entry pairs a function number with an
address. Check the number against the original and the address against the
corresponding symbol in the rebuilt image.
"""

import struct

from config import hexa
from xbe import INSERTED


def inserted(things, game):
    """Return a report line and pass flag for each original inserted section."""
    lines = []
    built = things.built
    ours = {section.name: section for section in built.xbe.sections if section.flags & INSERTED}
    for section in game.sections:
        if not section.flags & INSERTED:
            continue
        mine = ours.get(section.name)
        if mine is None:
            lines.append((f'ABSENT {section.name}', False))
            continue
        held = built.xbe.read(mine.start, mine.size)
        theirs = game.read(section.start, section.size)
        said = library(things, held, theirs) if section.name == '.XTLID' else \
            None if held == theirs else 'its bytes are not the game\'s'
        lines.append((f'DIFFER {section.name}: {said}', False) if said else (f'MATCH  {section.name}', True))
    return lines


def library(things, held, theirs):
    """Report the first .XTLID difference, or None if all entries agree."""
    if len(held) != len(theirs) or held[:8] != theirs[:8]:
        return 'it is not the game\'s length or kind'
    for at in range(8, len(theirs) - 7, 8):
        number, address = struct.unpack_from('<II', theirs, at)
        mine, built = struct.unpack_from('<II', held, at)
        name = things.row_at.get(address)
        ours = things.ours(name) if name else None
        if mine != number or not isinstance(ours, int) or built != ours + things.built.moved:
            return f'its pair {(at - 8) // 8} is not the game\'s, {name or "which no row places"}'
    return None
