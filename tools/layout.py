"""Check section placement, aliases and the bytes after each match.

A byte comparison alone can miss a longer function or an unnamed object
between two symbols. Use the next known address to check the gap.
"""

import bisect

from config import hexa
from things import INT3


def follows(things, game, thing, start, starts):
    """Return the first layout discrepancy after or inside a match, or None.

    Check aliases inside the object first. Up to the next known address
    or section boundary, accept int3 padding after code and zeros after
    data. Past the stored extent, allow zeros in code padding too.

    Adjacent objects can leave no padding. Then compare the following
    bytes in both images, skipping four-byte linker fixups.
    """
    image, built = things.image, things.built
    end = start + thing.size
    index = bisect.bisect_right(starts, start)
    following = starts[index] if index < len(starts) else 1 << 32
    while following < end:
        said = second_name(things, thing, start, following)
        if said:
            return said
        index += 1
        following = starts[index] if index < len(starts) else 1 << 32
    section = game.section_of(start)
    stored = section.start + min(section.size, section.stored)
    padding = game.read(end, max(0, min(following, section.start + section.size) - end)) or b''
    pad = bytes([INT3]) if thing.code else b'\0'
    if not padding.strip(pad) or following > stored and not padding.strip(pad + b'\0'):
        return None
    ours = built.read(thing.address + thing.size, len(padding)) or b''
    fields = image.fields_in(thing.address + thing.size - 3, thing.address + thing.size + len(padding))
    filled = {field - thing.address - thing.size + k for field in fields for k in range(4)}
    if len(ours) == len(padding) and all(at in filled or ours[at] == padding[at] for at in range(len(padding))):
        return None
    if thing.code:
        return f'the game\'s function goes on past its {thing.size} bytes'
    return f'the game holds {len(padding)} bytes after its {thing.size}, up to {hexa(start + thing.size + len(padding))}, ' \
           f'that are neither zeros nor ours: the datum is longer, or another no row places follows it'


def second_name(things, thing, start, inner):
    """Check for a data alias at the same offset in both images.

    Return None for a matching alias. Report any other known address
    inside the object, including one inside a function.
    """
    name = None if thing.code else things.row_at.get(inner)
    if name is None:
        return f'the game\'s next row or place held, at {hexa(inner)}, lies inside it'
    if things.ours(name) != thing.address + inner - start:
        return f'the game has {name} +{inner - start:#x} inside it, at {hexa(inner)}, and ours has it elsewhere'
    return None


def kept(built, game, thing, start):
    """Return None if both addresses belong to sections of the same name.

    Otherwise report the missing section or the two different names.
    """
    mine, theirs = built.section_of(thing.address), game.section_of(start)
    if theirs is None:
        return f'the game has no section at {hexa(start)}'
    if mine is None:
        return 'the executable holds it in no section'
    if mine.name != theirs.name:
        return f'ours is in {mine.name}, and the game keeps it in {theirs.name}'
    return None
