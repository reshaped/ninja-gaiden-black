"""Compare the placeholder build with config/stub.txt.

    python3 tools/record.py IMAGE MAP
    python3 tools/record.py --write IMAGE MAP REPORT

Each source with a retail address range has one digest. Hash its symbols
in address order. Replace each relocation with a symbol and displacement
so moving unrelated code doesn't change the digest. Missing symbols leave
an explicit marker because LINK can discard code in the placeholder build.
Only a complete, matching disc-backed report permits a baseline update.
"""

import argparse
import bisect
import hashlib
import struct
from pathlib import Path

import coff
import report
from config import CONFIG, content, fail, recorded, save, splits, symbols
from image import Image, spelled

INT3 = 0xcc


def body(image, placed):
    """Read up to the next symbol or the end of the section or code range. Strip
    trailing int3 padding from functions.
    """
    start = placed.address
    section = image.section_of(start)
    if section is None:
        fail(f'{placed.symbol}: address outside the linked image')
    # The next symbol can follow file padding. Use the larger of the stored and loaded
    # sizes when checking that boundary.
    end = section.start + max(section.stored, section.size)
    following = image.next_symbol(start)
    if following is None or following > end:
        end = section.start + section.size
        if placed.function and image.in_code(start):
            end = min(end, image.code_end(start))
    else:
        end = following
    data = image.read(start, end - start) if end > start else None
    if not data or len(data) != end - start:
        fail(f'{placed.symbol}: unreadable symbol at {start:#x}')
    if placed.function:
        data = data.rstrip(bytes([INT3]))
        if not data:
            fail(f'{placed.symbol}: empty function at {start:#x}')
    return bytearray(data)


def check_discarded(directory, source, ranges, missing):
    """The stub link drops XOpenSoundtrackSong, the only function in
    soundtrack.c. Check the input object before accepting a digest that records
    every symbol as missing.
    """
    if source != 'sdk/xapi/soundtrack.c' or missing != ['XOpenSoundtrackSong']:
        fail(f'{source}: no symbols survived the placeholder link')
    path = directory / (source + '.obj')
    obj = coff.Object(path, content(path))
    expected = [r.end - r.start for r in ranges if r.section == '.text']
    definitions = [obj.sections[n] for n, entries in obj.symbols.items() if n in obj.sections
                   for sym in entries if sym.name == '_XOpenSoundtrackSong@8' and sym.kind == coff.FUNCTION
                   and sym.storage == coff.EXTERNAL and sym.value == 0]
    if len(definitions) != 1 or expected != [definitions[0].size] or not definitions[0].flags & coff.CODE:
        fail(f'{path}: missing or wrong-sized XOpenSoundtrackSong definition')
    section = definitions[0]
    names = {sym.index: sym.name for entries in obj.symbols.values() for sym in entries}
    targets = {names.get(struct.unpack_from('<I', obj.data, section.relocations + i * 10 + 4)[0])
               for i in range(section.count)}
    calls = {'_sprintf', '__imp__RtlInitAnsiString@8', '__imp__NtCreateFile@36', '_XapiSetLastNTError@4'}
    if not calls <= targets:
        fail(f'{path}: missing soundtrack reference to {min(calls - targets)}')


def made(image, rows, sources, objects=None):
    """Return a digest for each source with an assigned range."""
    named = {}
    for placed in image.symbols:
        for name in (placed.symbol, spelled(placed.symbol)):
            named.setdefault(name, placed)
    labels = {}
    for placed in image.symbols:
        labels.setdefault(placed.address, placed.symbol)
    starts = sorted(labels)

    def label(target):
        index = bisect.bisect_right(starts, target) - 1
        return f'{labels[starts[index]]}+{target - starts[index]:#x}' if index >= 0 else f'{target:#x}'

    owner = owners(sources)
    digests = {source: hashlib.sha256() for source in sources if sources[source]}
    missing = {source: [] for source in digests}
    found = set()
    for row in rows:
        source = owner(row.address)
        if source is None:
            continue
        digest = digests[source]
        placed = named.get(row.name)
        if placed is None:
            missing[source].append(row.name)
            digest.update(f'{row.name} none\n'.encode())
            continue
        found.add(source)
        held = body(image, placed)
        said = []
        for field in image.fields_in(placed.address, placed.address + len(held)):
            at = field - placed.address
            if at + 4 > len(held):
                fail(f'{row.name}: relocation at {field:#x} crosses the symbol boundary')
            word, = struct.unpack_from('<I', held, at)
            target = word if image.fields[field] else (field + 4 + word) & 0xffffffff
            said.append(f'+{at:#x} {label(target)}')
            held[at:at + 4] = bytes(4)
        digest.update(f'{row.name} {len(held)}\n'.encode() + bytes(held) + '\n'.join(said).encode() + b'\n')
    if objects is not None:
        for source in sorted(digests.keys() - found):
            check_discarded(objects, source, sources[source], missing[source])
        print(f'record: {sum(map(len, missing.values())):,} absent names across '
              f'{sum(bool(names) for names in missing.values())} sources')
    return {source: digest.hexdigest() for source, digest in digests.items()}


def owners(sources):
    """Look up a source by retail address. Shared symbols may have no owner."""
    ranges = sorted((range_.start, range_.end, source) for source, held in sources.items() for range_ in held)
    starts = [start for start, _, _ in ranges]

    def owner(address):
        index = bisect.bisect_right(starts, address) - 1
        return ranges[index][2] if index >= 0 and address < ranges[index][1] else None
    return owner


def proved(proof, sources, rows=None):
    """Require a passing report and at least one named row per recorded source."""
    if rows is None:
        rows = symbols()
    report.checked(proof, rows)
    owner = owners(sources)
    seen = {owner(row.address) for row in rows}
    expected = [source for source, ranges in sources.items() if ranges]
    for source in expected:
        if source not in seen:
            fail(f'{source}: no named symbol in the assigned ranges')
    return expected


def differing(now, record):
    """Report missing, extra and changed digests."""
    missing = [f'{source}: missing digest' for source in sorted(now.keys() - record.keys())]
    extra = [f'{record[source][1]}: no assigned ranges for {source}' for source in sorted(record.keys() - now.keys())]
    changed = [f'{source}: stub digest changed' for source, digest in now.items()
               if source in record and digest != record[source][0]]
    return missing + extra + changed


def hold(now, path=CONFIG / 'stub.txt'):
    """Check the complete baseline without modifying it."""
    if not Path(path).is_file():
        fail(f'{path}: missing baseline')
    record = recorded(path)
    if not record:
        fail(f'{path}: empty baseline')
    problems = differing(now, record)
    if problems:
        fail(*problems)
    return record


def main():
    parser = argparse.ArgumentParser(usage=__doc__.split('\n\n')[1].strip())
    parser.add_argument('--write', action='store_true')
    parser.add_argument('image')
    parser.add_argument('map')
    parser.add_argument('proof', nargs='?')
    arguments = parser.parse_args()
    if arguments.write != bool(arguments.proof):
        parser.error('--write takes the proof, and only --write does')
    sources, rows = splits(), symbols()
    now = made(Image(arguments.image, arguments.map), rows, sources, Path(arguments.image).parent / 'obj')
    if arguments.write:
        held = proved(arguments.proof, sources, rows)
        lines = ''.join(f'{source} {now[source]}\n' for source in held)
        save(CONFIG / 'stub.txt', ('# Stub build digests, by source. See tools/record.py.\n' + lines).encode())
        print(f'record: wrote {len(held):,} digests')
        return
    record = hold(now)
    print(f'record: {len(record):,} digests match, {len(sources) - len(record)} sources have no assigned ranges')


if __name__ == '__main__':
    main()
