"""Read the names of references in Visual C++ assembly listings.

make and make exact request one /FAc listing per C or C++ object. With /GL the
compiler writes it at link time. Several objects can list a definition of
the same function. The map identifies the object whose code survived.

A function runs from NAME PROC to NAME ENDP. Exception handlers and other
runs of code in separate sections start with SECTION SEGMENT, each with
its own offsets. Labels mark places within a run. An instruction gives
the offset, the bytes (sometimes on several lines) and the text. The
operands name the fields in the order they occur in the instruction.

      00000	8b 04 8d 08 00
	00 00		 mov	 eax, DWORD PTR ?table@@3PAHA[ecx*4+8]
      00005	e8 00 00 00 00	 call	 ?g@@YAHH@Z		; g
      00030	00 00 00 00	 DD	 $L296

C names start with _ or @, C++ names with ?, and local labels with $L.
The unlinked bytes give the displacement from the named symbol. Frame
slots such as $T1 = -80 and arguments such as _i$ are local to the
function and name no linker field.
"""

import re
import struct
from collections import Counter, defaultdict
from pathlib import Path
from typing import NamedTuple

from config import CONFIG, content, fail, hexa, rows
from things import literal_size

PROC = re.compile(r'^(\S+)\s+PROC NEAR')
ENDP = re.compile(r'^(\S+)\s+ENDP')
SEGMENT = re.compile(r'^\S+\tSEGMENT\b')
# Stack slots relative to ebp or esp.
FRAME = re.compile(r'^(\S+) = -?[0-9]+\b')
LABEL = re.compile(r'^([^\s;:]+):$')
INSTRUCTION = re.compile(r'^  ([0-9a-f]{5})\t((?:[0-9a-f]{2} ?)+)(?:\t(.*))?$')
MORE = re.compile(r'^\t((?:[0-9a-f]{2} ?)+)(?:\t(.*))?$')
# Symbols, statics and labels in instruction operands.
NAME = re.compile(r'(?<![\w?@$])[?_$@][\w?@$]*')
UNWIND = re.compile(r'^xdata\$x\s+SEGMENT\n(.*?)^xdata\$x\s+ENDS', re.M | re.S)


def names(text, frame=()):
    """Return the operands in instruction order, excluding stack slots and arguments."""
    text = text.split(';')[0]
    return [name for name in NAME.findall(text) if not name.endswith('$') and name not in frame]


def functions(text):
    """Collect procedures, their stack slots and one run of instructions per
    section. Exception handlers can live in a separate run."""
    found, runs, last, frame = [], None, None, set()
    for line in text.splitlines():
        start = PROC.match(line)
        if start:
            if runs is not None:
                fail(f'{symbol}: missing ENDP')
            symbol = start[1]
            runs = [([(symbol, 0)], [])]
            continue
        if runs is None:
            place = FRAME.match(line)
            if place:
                frame.add(place[1])
            continue
        end = ENDP.match(line)
        if end:
            if end[1] != symbol:
                fail(f'{symbol}: unexpected ENDP for {end[1]}')
            found.append((symbol, frame, runs))
            runs, last, frame = None, None, set()
            continue
        if SEGMENT.match(line):
            runs.append(([], []))
            last = None
            continue
        label = LABEL.match(line)
        if label:
            runs[-1][0].append((label[1], None))
            last = None
            continue
        instruction = INSTRUCTION.match(line)
        if instruction:
            last = [int(instruction[1], 16), bytes.fromhex(instruction[2].replace(' ', '')), instruction[3] or '']
            marks, instructions = runs[-1]
            marks[:] = [(name, last[0] if at is None else at) for name, at in marks]
            instructions.append(last)
            continue
        more = MORE.match(line)
        if more and last is not None:
            last[1] += bytes.fromhex(more[1].replace(' ', ''))
            if more[2] and not last[2].strip():
                last[2] = more[2]
            continue
        last = None
    if runs is not None:
        fail(f'{symbol}: missing ENDP')
    return found


class Run(NamedTuple):
    source: str
    data: bytes
    operands: dict
    tables: dict


def unwind_tables(text, marks):
    """LINK can fold identical handlers whose private $T records have
    different numbers. Compare the records by slot and their jump targets
    by offset in this handler. Public names keep their spelling."""
    labels = dict(marks)
    tables = {}
    for block in UNWIND.findall(text):
        words = re.sub(r';[^\n]*', '', block).split()
        slots = {name: i for i, name in enumerate(words) if re.fullmatch(r'\$T\d+', name)}
        if not slots:
            continue

        def local(match):
            name = match[0]
            if name in slots:
                return f'$T[{slots[name]}]'
            if name in labels and labels[name] is not None:
                return f'$L[{labels[name]}]'
            return name

        record = re.sub(r'\$[LT]\d+', local, ' '.join(words))
        for name, slot in slots.items():
            tables[name] = record, slot
    return tables


def selected(image, start, candidates):
    """Discard bodies whose instructions differ from the linked code.
    A candidate must account for the entire run, including its fixups."""
    if len(candidates) == 1:
        return candidates[0]
    if any(run.data != candidates[0].data for run in candidates):
        matching = []
        for run in candidates:
            linked = image.read(start, len(run.data))
            if linked is None:
                continue
            held = bytearray(run.data)
            for field in image.fields_in(start, start + len(held)):
                i = field - start
                held[i:i + 4] = linked[i:i + 4]
            if held == linked:
                matching.append(run)
        if not matching:
            fail(f'{hexa(start)}: no listing matches the linked instructions')
        candidates = matching
    first = candidates[0]
    for other in candidates[1:]:
        if len(first.data) != len(other.data):
            fail(f'{hexa(start)}: conflicting run lengths in {first.source} and {other.source}')
        for field in sorted(first.operands.keys() | other.operands.keys()):
            left, right = first.operands.get(field), other.operands.get(field)
            if left == right:
                continue
            if left and right and left[1] == right[1] and left[0] in first.tables and \
                    first.tables[left[0]] == other.tables.get(right[0]):
                continue
            fail(f'{hexa(field)}: conflicting operands in {first.source} {left} and {other.source} {right}')
    return first


def read(directory, image, sources, rename=None):
    """Map each linked field to the compiler's symbol and signed addend."""
    ours = {}
    for placed in image.symbols:
        owner = placed.owner if placed.owner.endswith('.obj') else ''
        key = placed.symbol, owner.replace('\\', '/')
        if ours.setdefault(key, placed.address) != placed.address:
            ours[key] = None
    candidates = defaultdict(list)
    for source in sorted(sources):
        if not source.endswith(('.c', '.cpp')):
            continue
        path = Path(directory) / f'{source}.obj.cod'
        text = content(path).decode('latin-1').replace('\r\n', '\n')
        if not text.strip():
            fail(f'{path}: empty listing')
        procedures = functions(text)
        if not procedures and not re.search(r'^END\s*\Z', text, re.M):
            fail(f'{path}: incomplete listing')

        def address(name):
            if rename:
                name = rename(source, name)
            for owner in (source + '.obj', path.stem, ''):
                if (name, owner) in ours:
                    return ours[name, owner]
            return None

        for symbol, frame, runs in procedures:
            # Select the whole procedure, even when the map credits its
            # handlers to the shared CIL module.
            if address(symbol) is None:
                continue
            for marks, instructions in runs:
                starts = {at - offset for name, offset in marks
                          if offset is not None and (at := address(name)) is not None}
                if not starts:
                    continue
                if len(starts) != 1:
                    fail(f'{path}: map labels disagree on the start of {symbol}')
                start = starts.pop()
                data, operands = bytearray(), {}
                for offset, held, instruction in instructions:
                    if offset != len(data):
                        fail(f'{path}: discontinuous listing for {symbol} at {offset:#x}')
                    data.extend(held)
                    at = start + offset
                    fields = image.fields_in(at, at + len(held))
                    if not fields:
                        continue
                    if fields[-1] + 4 > at + len(held):
                        fail(f'{path}: incomplete fixup at {hexa(fields[-1])}')
                    given = names(instruction, frame)
                    if len(fields) != len(given):
                        continue
                    for field, name in zip(fields, given):
                        distance, = struct.unpack_from('<i', held, field - at)
                        operands[field] = (rename(source, name) if rename else name, distance)
                        data[field - start:field - start + 4] = bytes(4)
                handler = any(name.startswith('__ehhandler$') for name, _ in marks)
                tables = unwind_tables(text, marks) if handler else {}
                candidates[start].append(Run(source, bytes(data), operands, tables))

    listed = {}
    for start, runs in candidates.items():
        chosen = selected(image, start, runs)
        for field, operand in chosen.operands.items():
            if field in listed:
                fail(f'{chosen.source}: overlapping listing runs at {hexa(field)}')
            listed[field] = operand
    return listed


def coverage(image, listed):
    """Only assembly, import stubs and ambiguous initializers lack listings."""
    if not listed:
        fail('the listings identify no operands')
    copies = Counter((s.symbol, s.owner) for s in image.symbols)
    counts = Counter()
    for field in image.field_list:
        if field in listed or not image.in_code(field):
            continue
        index = image.start_index(field)
        if index < 0:
            fail(f'{hexa(field)}: no symbol or listing for fixup')
        at, name, _, owner = image.symbols[index]
        if owner.endswith('.asm.obj'):
            counts['assembly'] += 1
        elif owner == 'kernel.obj' and field == at + 2 and image.fields[field] and image.read(at, 2) == b'\xff\x25':
            # Direct imports use a COFF jump to the named import slot.
            target, = struct.unpack('<I', image.read(field, 4))
            slots = [s.address for s in image.symbols if s.symbol == '__imp_' + name]
            if slots != [target]:
                fail(f'{hexa(field)}: expected the import slot for {name}')
            counts['kernel imports'] += 1
        elif owner.startswith('xboxkrnl.def:') and field == at + 2 and image.read(at, 2) == b'\xff\x25':
            counts['kernel imports'] += 1
        elif re.fullmatch(r'_\$E\d+', name) and copies[name, owner] > 1:
            counts['static initializers'] += 1
        else:
            fail(f'{hexa(field)}: missing listing operand for {name} in {owner}')
    return ', '.join(f'{counts[key]} {key}' for key in sorted(counts)) or 'no fallbacks'


def literal_copy(things, name, field, base, target):
    """A use row of layout.txt names a second copy of a literal that LINK
    folded. Require that row and the complete literal bytes."""
    size = literal_size(name)
    if not size or field is None:
        return False
    built = things.built
    choice = ['use', hexa(field + built.moved), hexa(target + built.moved)]
    if not any(row == choice for _, row, _ in rows(CONFIG / 'layout.txt')):
        return False
    data = built.read(base, size)
    return data is not None and data == built.read(target, size)


def resolve(things, target, operand, field=None):
    """Subtract the signed addend from the decoded target to find the base
    address of a local symbol missing from the map. If the map gives a base,
    require it to agree unless layout.txt names a second copy of the literal.
    """
    name, offset = operand
    base = things.ours(name)
    if base is None:
        return target - offset
    if isinstance(base, int):
        if base + offset == target or (not offset and literal_copy(things, name, field, base, target)):
            return base
    elif target - offset in things.named[name]:
        return target - offset
    where = ''
    if field is not None:
        index = things.image.start_index(field)
        owner = things.image.symbols[index].owner if index >= 0 else ''
        where = f'{owner} {hexa(field)}: '.lstrip()
    raise ValueError(f'{where}listing names {name}{offset:+#x}, but the linked target is {hexa(target)}')
