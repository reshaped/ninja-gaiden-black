"""Compare tables the linker assembles from multiple object files.

For example, C++ initializers appear between __xc_a and __xc_z in link
order. Check the functions first so a change in order can be reported
separately from a missing or different initializer.
"""

import struct

from config import hexa


def gathered(comparison, thing, start, end, who):
    """Compare the rebuilt table with the original range [start, end).

    Check the first word directly. For each remaining entry, take the
    first unused slot whose function matches and record the pairing
    under the table name (who). Return None if the tables agree in order,
    otherwise a description of the differences.
    """
    things, built, game = comparison.things, comparison.built, comparison.game
    ours = [things.target(thing.address + at) if thing.address + at in comparison.image.fields else
            struct.unpack('<I', built.read(thing.address + at, 4))[0] for at in range(0, thing.size, 4)]
    theirs = list(struct.unpack(f'<{(end - start) // 4}I', game.read(start, end - start)))
    if ours[:1] != theirs[:1]:
        return 'its first word is not the game\'s'
    taken, said = [], []
    for index, target in enumerate(theirs[1:], 1):
        for at, entry in enumerate(ours[1:], 1):
            function = things.holder(entry)
            if at not in taken and function and function.address == entry and not comparison.compare(function, target, None):
                reason = comparison.inside(function, entry, target)
                said.append(comparison.hold(function.symbol, entry, target, who) if reason is False else reason)
                taken.append(at)
                break
        else:
            said.append(f'no function of ours is the game\'s at {hexa(target)}, its entry {index}')
    if len(ours) != len(theirs):
        said.append(f'it holds {len(ours) - 1} entries, and the game\'s {len(theirs) - 1}')
    said = [reason for reason in said if reason]
    if not said and taken != sorted(taken):
        said.append('its entries are the game\'s, in another order')
    return '; '.join(said) or None
