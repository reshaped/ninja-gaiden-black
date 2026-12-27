"""Prepare read-only data for the link.

LINK sorts the SDK and game tables in .ard by subsection, then arranges the
.rdata COMDATs with /ORDER. Compile an array of pointers to the game strings to
recover their decorated names. The /GL- probes supply the literals that
belong among the early tables.
"""

import os
import re
import struct
import subprocess
import sys
from pathlib import Path

import coff
import linkdata
import sdkorder
from config import CONFIG, content, fail, hexa, macros, rows, save
from image import spelled

# The import address table comes first, then the library tables, then the game tables.
START, TABLES, POOL = 0x3e1668, 0x3e9170, 0x3fbe90
# With /DEBUG, LINK puts its directory immediately after the ordered pool.
WINE_DEBUG = 0x415ea0
# These are literals in the sources and headers, without a text macro.
BUILTINS = {'??_C@_08FCIBIDEF@t?3?2$u?2?$CFs?$AA@': 0x3e197c,
            '??_C@_0BB@MOGOBHAF@list?$DMT?$DO?5too?5long?$AA@': 0x40fc40,
            '??_C@_00CNPNBAHC@?$AA@': 0x3e93e8}
# A second empty string is shared by the two calls that join the root
# path to an empty suffix. An extra terminator gives /GF a distinct key.
ROOT_SUFFIX = r'"\0"'
ROOT_JOINS = {'src/file/partition.cpp': 'path', 'src/sound/stream.cpp': 'adx_root_path'}
# Local compiler scope tables, in each object's section order. The
# generated $T labels depend on the compiler's internal numbering.
HANDLERS = {
    'thread.c': [0x3e1948],
    'lstr_wide.c': [0x3e1958],
    'fiber.c': [0x3e1968],
    'lstr_ansi.c': [0x3e19f0, 0x3e1a00],
    'rtl_heap.c': [0x3e1ca0, 0x3e1cb0, 0x3e1cc0],
    'rtl_heap_realloc.c': [0x3e1cd0],
    'adxm.c': [0x3e2940, 0x3e2988, 0x3e2cb0, 0x3e2e18],
    'wxfic.c': [0x3e4958, 0x3e49a0, 0x3e49e8, 0x3e4a30],
    'onexit.c': [0x3e83a0],
    'array_iterators.cpp': [0x3e83b0, 0x3e83c0, 0x3e83d0],
    'type_info.cpp': [0x3e8400],
    'fclose.c': [0x3e8410],
    'tidtable.c': [0x3e8420],
    'free.c': [0x3e8430],
    'realloc.c': [0x3e8580],
    'exit.c': [0x3e8590],
    'msize.c': [0x3e85a0],
    'terminate.cpp': [0x3e85b0, 0x3e85c0],
    'lock.c': [0x3e85d0],
    'write.c': [0x3e85e0],
    'fflush.c': [0x3e85f0],
    'close.c': [0x3e8608],
    'input.c': [0x3e8b98],
    'mbctype.c': [0x3e8ba8],
    'lseek.c': [0x3e8bb8],
    'initcrit.c': [0x3e8f38],
    'closeall.c': [0x3e8f48],
    'osfinfo.c': [0x3e8f58],
    'commit.c': [0x3e8f68],
    'read.c': [0x3e8f78],
    'frame.cpp': [0x3e9100, 0x3e9118, 0x3e9128, 0x3e9140],
    'bad_pointer.c': [0x3e9150, 0x3e9160],
    'secchk.c': [0x415ea0],
    'secfail.c': [0x416070],
}


def real_layout(path=CONFIG / 'reals.txt'):
    """Yield the aligned address and width of each floating-point constant."""
    end = 0
    for where, fields, _ in rows(path):
        if len(fields) < 2 or not re.fullmatch(r'0x[0-9a-f]{8}', fields[0]):
            fail(f'{where}: expected a starting address and widths')
        address = int(fields[0], 16)
        if address < end:
            fail(f'{where}: overlapping floating-point constants')
        for width in fields[1:]:
            if width not in ('4', '8'):
                fail(f'{where}: expected a width of 4 or 8 bytes')
            size = int(width)
            address = (address + size - 1) & -size
            yield address, size
            address += size
        end = address


def reals(game, path=CONFIG / 'reals.txt'):
    """Derive __real@ keys from disc bytes. The objects supply the values."""
    result = {}
    for address, size in real_layout(path):
        section = game.section_of(address)
        if not section or section.name != '.rdata' or address + size > section.start + min(section.size, section.stored):
            fail(f'{hexa(address)}: floating-point constant outside stored .rdata')
        key = '__real@' + game.read(address, size)[::-1].hex()
        if key in result:
            fail(f'{hexa(address)}: duplicate floating-point key')
        result[key] = address
    return result


def string_names(obj, targets):
    """Each DIR32 relocation in the probe names one pooled string."""
    arrays = [s for s in obj.sections.values() if s.name == '.data' and s.size]
    if len(arrays) != 1 or arrays[0].size != len(targets) * 4 or arrays[0].count != len(targets):
        fail(f'{obj.path}: expected a pointer per string literal')
    table = arrays[0]
    names = {s.index: s.name for group in obj.symbols.values() for s in group}
    found, used = {}, set()
    for i in range(table.count):
        pos, number, kind = struct.unpack_from('<IIH', obj.data, table.relocations + i * 10)
        name = names.get(number, '')
        if kind != 6 or pos % 4 or pos >= table.size or pos in used or not name.startswith('??_C@') or name in found:
            fail(f'{obj.path}: invalid string reference at {pos}')
        found[name] = targets[pos // 4]
        used.add(pos)
    return found


def compile_object(path, *options):
    obj = path.with_suffix('.obj')
    subprocess.run([sys.executable, 'tools/compile.py', str(obj), str(path), *options], check=True)
    return obj


def strings(directory, table):
    # Named character arrays have their own storage. The remaining
    # text.inc definitions are the same inputs used by the game sources.
    named = set(table.values())
    files, literals = {}, {}
    for row in macros():
        if row.kind not in ('text', 'wide') or row.source.endswith('.asm') or \
                not START <= row.address < 0x416070 or row.address in named:
            continue
        if row.source not in files:
            path = Path('build/gen') / Path(row.source).with_suffix('') / 'text.inc'
            files[row.source] = dict(line.split(' ', 2)[1:] for line in path.read_text().splitlines())
        value = files[row.source][row.name]
        literals[value] = min(row.address, literals.get(value, row.address))
    literals[ROOT_SUFFIX] = 0x414878
    source = directory / 'literals.c'
    lines = ['const void *literals[] = {\n', *(s + ',\n' for s in literals), '};\n']
    save(source, ''.join(lines).encode())
    path = compile_object(source, '/GF', '/O2')
    return string_names(coff.Object(path, content(path)), list(literals.values()))


# Six named definitions occur among the game literals. They must be
# separate COMDATs for /ORDER. The earlier tables contain identical rows
# with different addresses, so cannot undergo identical COMDAT folding.
POOLED = {'title_root', 'unread_3fbe94', 'first_float_mask', 'online_task_handles', 'title_update_data',
          'other_title_save_name_format'}
ITEM_NAMES = 0x3e93ec
SEPARATE = {'src/online/live.cpp': ('online_task_handles', '#define ONLINE_TASKS'),
            'src/online/logon_screen.cpp': ('title_update_data', '#include "online/logon_screen/values.inc"')}


def segment(address):
    return f'.ard${address:08x}'


def directives(source, text, constants):
    """Wrap each definition and initializer in const_seg, except for the COMDATs
    controlled by /ORDER. The fourteen item names share the segment of their
    pointer array.
    """
    if source in ROOT_JOINS:
        call = f'root_path_join({ROOT_JOINS[source]}, '
        if text.count(call + '"");') != 1:
            fail(f'{source}: expected one empty suffix in root_path_join')
        text = text.replace(call + '"");', call + ROOT_SUFFIX + ');')
    if source == 'src/unit/records.cpp':
        constants = dict(constants, item_component_names=None)
    for name, entry in constants.items():
        # Match the whole declaration, even when it spans several lines.
        pattern = rf'^((?:extern |const )[^;=]*\b{re.escape(name)}\b[^;=]*=[^;]*;)'
        if name in POOLED:
            replacement = r'__declspec(selectany) \1'
        else:
            address = entry.address if entry else ITEM_NAMES
            replacement = f'#pragma const_seg("{segment(address)}")\n' + r'\1' + '\n#pragma const_seg()'
        text, count = re.subn(pattern, replacement, text, flags=re.MULTILINE)
        if count != 1:
            fail(f'{source}: expected one definition of {name}, found {count}')
    return text


def separate(source, text):
    """Compile the two constants as native COMDATs with their original includes.
    Leave the online code under /GL. Packaging the constants in their original
    files changes register allocation in trail_haze_queue.
    """
    name, last = SEPARATE[source]
    header = re.search(r'^' + re.escape(last) + r'.*$', text, re.MULTILINE)
    match = re.search(r'^__declspec\(selectany\) (extern [^;\n=]*\b' + name + r'\b[^;\n=]*) = [^;]+;',
                      text, re.MULTILINE)
    if not header or not match or header.end() >= match.start():
        fail(f'{source}: expected header and definition of {name}')
    unit = text[:header.end()] + '\n' + match[0] + '\n'
    return text[:match.start()] + match[1] + ';' + text[match.end():], unit


def dial(obj, number, targets):
    """Group the six dial messages under one /ORDER key. Retail address order
    reverses the MASM definitions. Move each label with its message so the
    writable pointer table still refers to the right string.
    """
    section = obj.sections[number]
    keys = obj.symbols[number][1:]
    if not keys or section.count or {s.name for s in keys} != targets.keys():
        fail(f'{obj.path}: expected the six dial messages without fixups')
    keys.sort(key=lambda s: targets[s.name].address)
    key = keys[0]
    first = targets[key.name].address
    body = bytearray()
    covered = bytearray(section.size)
    for symbol in keys:
        row = targets[symbol.name]
        offset = row.address - first
        stop = symbol.value + row.length + 1
        if offset != ((len(body) + 3) & -4) or stop > section.size or any(covered[symbol.value:stop]):
            fail(f'{obj.path}: invalid offset for {row.name}')
        covered[symbol.value:stop] = b'\1' * (row.length + 1)
        body.extend(bytes(offset - len(body)))
        at = section.offset + symbol.value
        if obj.data[at + row.length]:
            fail(f'{obj.path}: missing terminator for {row.name}')
        body.extend(obj.data[at:at + row.length + 1])
        struct.pack_into('<I', obj.data, obj.at(symbol.index) + 8, offset)
    if any(obj.data[section.offset + i] for i, used in enumerate(covered) if not used):
        fail(f'{obj.path}: unexpected data between dial messages')
    body.extend(bytes(-len(body) % 4))
    obj.rename(key, '_' + key.name)
    obj.replace_body(number, body)
    obj.align(section, 4)
    obj.package(number, key)
    return '_' + key.name, first


class Order:
    """Collect the fixed extents of the read-only data and the public keys
    that will be placed by /ORDER. The two groups meet at POOL."""

    def __init__(self, directory, table, variables, game):
        self.table = table
        self.names = strings(directory, table) | BUILTINS | reals(game)
        self.names.update((name, address) for name, address in table.items() if name.startswith('??_7'))
        self.names.update({'??_7LaunchPanel@@6B@': 0x403fa4, '??_7LaunchPart@@6B@': 0x403fb0})
        self.sizes = {v.address: v.size for v in variables if v.constant and v.address < POOL}
        self.sizes[ITEM_NAMES] = 211  # Bytes for 14 strings, including alignment between them.
        self.include = {v.key: v.address for v in variables if v.name in POOLED}
        self.order = {name: t for name, t in self.names.items() if POOL <= t < 0x415ea0}
        self.order.update(self.include)
        self.early_keys = {name: address for name, address in self.names.items()
                           if name.startswith('__real@') and TABLES <= address < POOL or address == 0x3e93e8}
        self.literals = {}

    def probe(self, source, obj):
        """Collect the thirty floats and the empty string that precede the
        shared pool. Each value comes from a compiled game object."""
        for number, section in obj.sections.items():
            if section.name != '.rdata' or not section.flags & coff.COMDAT:
                continue
            for symbol in obj.symbols[number]:
                if symbol.name not in self.early_keys:
                    continue
                data = obj.data[section.offset:section.offset + section.size]
                value = bytes.fromhex(symbol.name[7:])[::-1] if symbol.name.startswith('__real@') else b'\0'
                if section.count or symbol.value or value != data:
                    fail(f'{source}: invalid literal {symbol.name}')
                if self.literals.setdefault(symbol.name, data) != data:
                    fail(f'{source}: inconsistent literal {symbol.name}')

    def early(self, directory):
        """Place each literal next to its table. With SELECT_LARGEST, LINK
        takes this first definition over the equal-sized LTCG COMDAT."""
        output = directory / 'early.obj'
        writer = coff.Writer()
        for name, address in self.early_keys.items():
            if name not in self.literals:
                fail(f'no compiler literal for {name} at {hexa(address)}')
            data = self.literals[name]
            self.sizes[address] = len(data)
            writer.add(segment(address), 0x40100040 | coff.COMDAT, data, [(name, 0, False, True)])
        obj = coff.Object(output, writer.write())
        for number in obj.sections:
            obj.select(number, coff.IMAGE_COMDAT_SELECT_LARGEST)
        save(output, obj.data)
        return output

    def native(self, source, obj):
        """Rename native contributions in place. Three objects also need changes
        to the order or spacing within .rdata.
        """
        if source == 'sdk/sofdec/mpv/idct.c':
            # These six doubles come from the imported IDCT factors.
            emitted = {s.name for n, group in obj.symbols.items() if n > 0 for s in group}
            for address in range(0x3e8170, 0x3e81a0, 8):
                if not any(self.names.get(name) == address for name in emitted):
                    fail(f'{source}: missing IDCT factor at {hexa(address)}')
        private = iter(HANDLERS.get(Path(source).name, ()))
        parts = {}
        for number, section in obj.sections.items():
            if section.name != '.rdata' or not section.size:
                continue
            keys = sorted(obj.symbols[number][1:], key=lambda s: s.value)
            first = keys[0].name
            if source == 'src/stage/set/hori_dial.asm':
                targets = {r.name: r for r in macros() if r.source == source and r.kind == 'text'}
                name, start = dial(obj, number, targets)
                self.order[name] = start
                return obj.data
            if section.flags & coff.COMDAT:
                if first.startswith('$T'):
                    start = next(private, None)
                    if start is None:
                        fail(f'{source}: unexpected scope table {first}')
                elif first in self.order:
                    continue
                else:
                    start = self.names.get(first)
                    # The update and encoder objects each have their own copy
                    # of a pooled string. ADX also shares a float with Direct3D.
                    name = sdkorder.renamed(source, first)
                    if name != first:
                        obj.rename(keys[0], name)
                        start = {0x3e1694: 0x3e1988, 0x3e40d8: 0x3e4648, 0x3e4644: 0x3e4644}[start]
                # The security messages separate two private scope tables.
                # Neither table has a public key that /ORDER can use.
                # The secchk scope table and the first two security messages
                # occupy 28 bytes here. Swap them with the directory as a unit.
                if os.environ.get('WINE') and start in (WINE_DEBUG, 0x415eac, 0x415eb8):
                    start = linkdata.DEBUG + start - WINE_DEBUG
                if start == 0x416070:
                    obj.subsection(number, '.rdata$d_scope')
                    continue
                if start and 0x415eac <= start < 0x416070:
                    end = min(t for t in (*self.names.values(), 0x416070) if t > start)
                    parts[number] = [(keys[0], section.size, f'.rdata$c{start:08x}', end - start, 0x40100040)]
                    continue
                if not start or start >= TABLES:
                    continue
            elif source.endswith('/support.asm'):
                start = 0x3e861c
            elif source.endswith('/ctrandisp.asm'):
                start = 0x3e8660
            else:
                addresses = [self.table.get(spelled(k.name)) for k in keys]
                if not all(t and START <= t < TABLES for t in addresses):
                    fail(f'{source}: unknown read-only definition')
                start = addresses[0]
                if any(t != start + k.value for t, k in zip(addresses, keys)):
                    parts[number] = []
                    for index, (key, address) in enumerate(zip(keys, addresses)):
                        stop = keys[index + 1].value if index + 1 < len(keys) else section.size
                        size = stop - key.value
                        self.sizes[address] = size
                        parts[number].append((key, size, segment(address), size, 0x40100040))
                    continue
            if self.sizes.setdefault(start, section.size) != section.size:
                fail(f'{source}: inconsistent size at {hexa(start)}')
            obj.subsection(number, segment(start))
        missing = next(private, None)
        if missing is not None:
            fail(f'{source}: missing scope table at {hexa(missing)}')
        return obj.divide(parts) if parts else obj.data

    def padding(self, directory):
        """Assemble only the unassigned intervals. Never supply a value
        for a variable, literal, pointer or scope table from this object."""
        source = directory / 'alignment.asm'
        lines = ['.386\n.model flat\noption dotname, casemap:none\n']
        sizes = {START: 0, **self.sizes}
        addresses = sorted(sizes) + [POOL]
        for current, following in zip(addresses, addresses[1:]):
            gap = following - current - sizes[current]
            if gap < 0:
                fail(f'overlapping read-only storage at {hexa(following)}')
            if gap:
                group = segment(current) + 'z'
                lines.append(f"{group} segment byte public readonly 'CONST'\n"
                             f"    db {gap} dup(0)\n{group} ends\n")
        save(source, (''.join(lines) + 'end\n').encode())
        return compile_object(source)
