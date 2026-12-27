"""Link named functions in retail order from compiler inputs.

    python3 tools/direct.py link
    python3 tools/direct.py check

Use symbols.txt and COFF objects to order the inputs. Probes supply symbol
information for /GL files. LINK writes the executable and imagebld.py rebases
the whole image. Check function addresses independently of the body comparisons
in verify.py.
"""

import os
import struct
import sys
import tomllib
from pathlib import Path, PureWindowsPath

import coff
import executable
import imagebld
import link
import linkdata
import readonly
import sdkorder
import segments
import setup
from config import CONFIG, code_ranges, content, disc_ranges, fail, hexa, rows, save, splits, symbols
from image import Image, addresses, function_rows, spelled
from xbe import Xbe

# The linked files, and the directory of what the link takes and leaves
OUT = Path('build')
BUILD = OUT / 'direct'
# The no-argument and copy constructors both occur in the compiler inputs.
CONSTRUCTORS = {'XnIpAddr::XnIpAddr': '??0XnIpAddr@@QAE@XZ',
                'XoCacheRange::XoCacheRange': '??0XoCacheRange@@QAE@ABV0@@Z'}
# Preserve the iterator alias and the stack arguments of the three state
# setters. Other builds take their addresses in four unused global pointers.
RETAIN = ('_sinh', '__cintrindisp2', '?vector_constructor_iterator@@YGXPAUElement@@IHP81@AEXXZ@Z',
          '?focus_states_set@@YAXPBUVertexRun@@@Z', '?caster_states_set@@YAXPBUVertexRun@@@Z',
          '?results_state_set@@YAXI@Z')


def destination(name, table):
    """Find the selected overload of a name, preferring a decorated row."""
    if name in table:
        return name
    short = spelled(name)
    if short not in table or CONSTRUCTORS.get(short, name) != name:
        return None
    if short in ('acos', 'asin', 'ceil', 'floor', 'pow') and name.startswith('?'):
        return None
    return short


def assembly(obj, number, functions):
    # One assembly file can publish several procedures. /ORDER acts on
    # their common contribution. The fastcall entry has a separate label.
    key = functions[0]
    if key.name == 'xnet_call_code':
        key = next(s for s in obj.symbols[number] if s.name == '@xnet_call_code@8')
    obj.package(number, key)
    return key


def prepare(source, obj, intermediate, table):
    """Yield (order, name) for each input the linker can order. Intermediate
    objects are represented by probes, which are never rewritten or linked."""
    for number, group in obj.sections.items():
        if not group.flags & coff.CODE or not group.size:
            continue
        functions = []
        for symbol in obj.symbols[number]:
            if symbol.kind != coff.FUNCTION:
                continue
            if source in sdkorder.INITIALIZERS and symbol.name in ('_$E1', '_$E3'):
                _, after = sdkorder.INITIALIZERS[source]
                name = sdkorder.renamed(source, symbol.name)
                obj.external(symbol, name)
                yield table[after] + int(symbol.name[-1]), name
                continue
            # The direct source gives the five empty callbacks external linkage.
            public = symbol.storage == coff.EXTERNAL or spelled(symbol.name) == segments.CALLBACKS.get(source)
            if destination(symbol.name, table) and (not intermediate or public):
                functions.append(symbol)
        if not functions:
            continue
        first = functions[0]
        row = destination(first.name, table)
        start = table[row] - first.value
        if intermediate:
            for symbol in functions:
                yield table[destination(symbol.name, table)], symbol.name
            continue
        if source.endswith('.asm'):
            key = assembly(obj, number, functions)
            # Some assembly contributions have a leading label or word.
            obj.align(group, 16 if start % 16 == 0 else 4 if start % 4 == 0 else 1)
            yield start, key.name
            continue
        if not group.flags & coff.COMDAT:
            fail(f'{source}: {first.name} needs function-level linking')
        if row in ('?_Xran@_String_base@std@@QBEXXZ', '_JumpToContinuation'):
            obj.align(group, 16)
        if row == 'mu_init':
            obj.align(group, 32)
        if row == 'XNetGetEthernetLinkStatus':
            # The kernel jump table that follows begins at a word boundary.
            obj.pad_code(number, 3)
        for symbol in functions:
            if symbol.storage == coff.STATIC:
                obj.external(symbol)
            yield table[destination(symbol.name, table)], symbol.name


def kernel(directory, exports, table, game):
    """Build long-form imports in the order of the original thunk table.
    Each slot must name one export from the definition file. The 15 calls
    without dllimport need separate jumps that LINK can place with /ORDER.
    """
    by_ordinal = {ordinal: name for name, ordinal in exports.items()}
    sections = [s for s in game.sections if s.name == '.rdata']
    if len(sections) != 1:
        fail('expected one .rdata section')
    section, = sections
    size = 4 * (1 + len(exports))
    data = game.read(section.start, size)
    if not data or size != readonly.START - section.start:
        fail('unexpected kernel import table size')
    *slots, end = struct.unpack(f'<{len(exports) + 1}I', data)
    if end or set(slots) != by_ordinal.keys():
        fail('kernel import slots differ from the definition file')
    obj = coff.Writer()
    linkdata.imports(obj, exports, [by_ordinal[n] for n in slots])
    for symbol in exports:
        name = symbol.removeprefix('__imp_')
        if spelled(name) not in table:
            continue
        obj.add('.text', 0x60100020 | coff.COMDAT, b'\xff\x25' + bytes(4), [(name, 0, True, True)],
                [(2, '__imp_' + name, coff.DIR32)])
    output = directory / 'kernel.obj'
    save(output, obj.write())
    return output


def supplemental(directory, constants, game):
    """Fill the declared gaps between read-only definitions. Keep every
    pointer as a COFF relocation, including the debug directory's RVAs.
    """
    obj = coff.Writer()
    flags = 0x40100040
    locations = {addr: key for key, addr in constants.names.items()}
    for start, end, pointers in disc_ranges():
        if not readonly.START <= start < readonly.POOL:
            continue
        if start == linkdata.DEBUG:
            continue
        if end > readonly.POOL or start in constants.sizes:
            fail(f'{hexa(start)}: invalid read-only input')
        data = bytearray(linkdata.table(game, start, end))
        fields, labels = [], []
        for field in pointers:
            offset = field - start
            target, = struct.unpack_from('<I', data, offset)
            if start <= target < end:
                key = f'$L{start}'
                if not labels:
                    labels.append((key, 0, False, True))
                distance = target - start
            elif target in locations:
                key, distance = locations[target], 0
            else:
                fail(f'{hexa(field)}: a pointer that has no linker name')
            struct.pack_into('<I', data, offset, distance)
            fields.append((offset, key, coff.DIR32))
        constants.sizes[start] = len(data)
        obj.add(readonly.segment(start), flags, data, labels, fields)
    if not os.environ.get('WINE'):
        entries = [row for _, row, _ in rows(CONFIG / 'layout.txt') if row[0] == 'codeview']
        if len(entries) != 1 or len(entries[0]) != 3:
            fail('expected one CodeView record in layout.txt')
        codeview, end = (int(value, 16) for value in entries[0][1:])
        records = linkdata.debug_records(game, codeview)
        if len(records[codeview]) != end - codeview:
            fail('unexpected CodeView record size')
        key = f'$L{codeview}'
        constants.sizes[linkdata.DEBUG] = len(records[linkdata.DEBUG])
        obj.add(readonly.segment(linkdata.DEBUG), flags, records[linkdata.DEBUG],
                [('_retail_debug_directory', 0, False, True)], [(i, key, coff.DIR32NB) for i in (20, 24)])
        obj.add('.rdata$e', flags, records[codeview], [(key, 0, False, True)])
    output = directory / 'extra.obj'
    save(output, obj.write())
    return output


def sections_object(directory):
    """Tie LTCG's float references to the two constants in D3D. LINK keeps
    the first definition on a tie under SELECT_LARGEST. Re-read the symbol
    indices after packaging each contribution.
    """
    path = directory / 'sections.obj'
    obj = coff.Object(path, content(path))
    expected = {'D3D_A$003d49ac': '__real@3f080000', 'D3D_A$003d4ad0': '__real@46000000'}
    for number, section in obj.sections.items():
        if section.name not in expected:
            continue
        keys = obj.symbols[number][1:]
        name = expected.pop(section.name)
        data = obj.data[section.offset:section.offset + section.size]
        if len(keys) != 1 or keys[0].name != name or section.count or '__real@' + data[::-1].hex() != name:
            fail(f'{path}: unexpected constant in {section.name}')
        obj.package(number, keys[0], coff.IMAGE_COMDAT_SELECT_LARGEST)
        obj = coff.Object(path, obj.data)
    if expected:
        fail(f'{path}: missing Direct3D section {min(expected)}')
    output = directory / 'ordered' / 'sections.obj'
    save(output, obj.data)
    return output


def inputs(directory, sources, table, constants, game):
    objects, order = [], {}
    texts = sdkorder.online_texts()
    space = sdkorder.spaces(table, texts)
    for index, source in enumerate(sources):
        # Keep the first /GL object first, so LTCG sees the same inputs.
        if index == 1:
            objects.append(sections_object(directory))
        # Ordinary calls need jumps through the same table as dllimport calls.
        if source.endswith('.def'):
            exports = linkdata.kernel_exports(source)
            objects.append(kernel(directory, exports, table, game))
            keys = (name.removeprefix('__imp_') for name in exports)
            entries = [(table[spelled(key)], key) for key in keys if spelled(key) in table]
        else:
            path = directory / 'obj' / (source + '.obj')
            data = content(path)
            intermediate = data.startswith(b'\0\0\xff\xff')
            probe = Path('build/probe') / (source + '.obj')
            obj = coff.Object(probe, content(probe)) if intermediate else coff.Object(path, data)
            if intermediate:
                constants.probe(source, obj)
            entries = list(prepare(source, obj, intermediate, table))
            ordered = data if intermediate else sdkorder.order(source, obj, table, space, texts)
            if not intermediate and (source.startswith('sdk/') or source == 'src/stage/set/hori_dial.asm'):
                # Assembly COMDAT packaging can move the section symbol.
                # Read the new indices before renaming native data.
                native = coff.Object(path, ordered)
                ordered = sdkorder.runtime(source, native, table)
                ordered = constants.native(source, coff.Object(path, ordered))
            if ordered != data:
                path = directory / 'ordered' / (source + '.obj')
                save(path, ordered)
            objects.append(path)
        for address, name in entries:
            if order.setdefault(name, address) != address:
                fail(f'{name} occurs at two positions in the link order')
    order.update(constants.order)
    objects.insert(1, supplemental(directory, constants, game))
    objects.insert(1, constants.early(directory))
    objects.insert(1, constants.padding(directory))
    for source in readonly.SEPARATE:
        objects.append(directory / 'obj' / Path(source).with_suffix('.data.cpp.obj'))
    # LINK adds the C leading underscore itself. Keep C++ and fastcall
    # decoration, and all public aliases of folded functions.
    names = sorted(order, key=order.get)
    save(directory / 'functions.ord', ''.join(name.removeprefix('_') + '\n' for name in names).encode())
    return objects


def relocation_padding(directory):
    """Reserve 25,556 bytes in the PE without adding any live pointers.

    LINK budgets two bytes in .reloc for each absolute reference before
    /OPT:REF discards this table. The Xbox image builder drops .reloc. The
    count includes what our own discarded functions need, so a new one in src
    changes it. frame_game_begin accounts for the last six.
    """
    count = 12_778
    name = '_relocation_padding'
    obj = coff.Writer()
    obj.add('.rdata$padding', 0x40300040 | coff.COMDAT, bytes(4 * count), [(name, 0, False, True)],
            [(4 * i, name, coff.DIR32) for i in range(count)])
    path = directory / 'relocation_padding.obj'
    save(path, obj.write())
    return path


def build():
    sources = list(splits())
    # In shared .bss subsections current_index follows scene_current,
    # mark_box_current follows model_camera_settings_index.
    for source in ('src/character/current.c', 'src/game/commons.c'):
        sources.remove(source)
        sources.insert(sources.index('src/game/boot.cpp') + 1, source)
    table = {r.name: r.address for r in symbols()}
    game = Xbe('orig/default.xbe')
    constants = readonly.Order(BUILD, table, segments.variables(), game)
    objects = inputs(BUILD, sources, table, constants, game)
    options = [f'/ORDER:@{BUILD}/functions.ord', *(f'/INCLUDE:{name}' for name in RETAIN)]
    options.extend(['/MERGE:.ad=.data', '/MERGE:.wbss=.data', '/MERGE:.zbss=.data'])
    options.extend(f'/MERGE:D3D_{group}=D3D' for group in 'ABCEFGH')
    options.append('/MERGE:.ard=.rdata')
    options.extend('/INCLUDE:' + name for name in constants.include)
    dos = BUILD / 'dos.exe'
    save(dos, linkdata.stub(0xc0))
    options.append(f'/STUB:{dos}')
    if wine := os.environ.get('WINE'):
        os.environ.update(WIBO=wine, WINEPREFIX=str((OUT / 'wine').resolve()),
                          WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree,mshtml=')
        # Keep the original PDB path and record size independent of the checkout.
        declared = tomllib.loads(content(CONFIG / 'xbe.toml').decode())['pe']['pdb_path']
        pdb = PureWindowsPath(imagebld.fact(content('orig/default.xbe'), declared, 'pe.pdb_path').decode('ascii'))
        OUT.joinpath('wine/drive_c', *pdb.parts[1:-1]).mkdir(parents=True, exist_ok=True)
        options.extend(['/INCREMENTAL:NO', '/DEBUG', '/RELEASE', f'/PDB:{pdb}'])
    else:
        # These two inputs reproduce the PE size and checksum in the XBE.
        # The original discarded objects and image version are unknown.
        objects.append(relocation_padding(BUILD))
        options.append('/VERSION:1.4304')
    link.link(OUT / 'default.exe', objects, options)


def sections(game, built):
    """Require the loaded layout and report raw differences independently."""
    if [s.name for s in built.sections] != [s.name for s in game.sections]:
        fail('unexpected section order')
    differences, problems = {}, []
    for target, actual in zip(game.sections, built.sections):
        for field in ('start', 'size', 'flags'):
            expected, found = getattr(target, field), getattr(actual, field)
            if expected != found:
                problems.append(f'{target.name} {field} is {found:#x}, expected {expected:#x}')
        left = game.read(target.start, target.size)
        right = built.read(actual.start, actual.size)
        if left is None or right is None:
            problems.append(f'{target.name}: incomplete section data')
        elif left != right:
            differences[target.name] = sum(a != b for a, b in zip(left, right)) + abs(len(left) - len(right))
    if problems:
        fail(*problems)
    return differences


def nonabsolute_differences(image, moved, game, built, section):
    """Keep differences in relative calls and jumps separate from absolute
    addresses. Include padding and the data merged into code sections."""
    start = section.start - moved
    left = game.read(section.start, section.size)
    right = built.read(section.start, section.size)
    mask = bytearray(section.size)
    for field in image.fields_in(start, start + section.size):
        offset = field - start
        if offset + 4 > section.size:
            fail(f'{section.name}: fixup crosses section end')
        mask[offset:offset + 4] = bytes([2 if image.fields[field] else 1]) * 4
    return [(section.start + i, mask[i]) for i, (a, b) in enumerate(zip(left, right))
            if a != b and mask[i] != 2]


def check_code(image, moved, game, built):
    """Compare all nine code sections outside absolute relocations."""
    names = {s.name for s in image.sections if s.flags & coff.CODE}
    code = [s for s in game.sections if s.name in names]
    if len(code) != 9:
        fail(f'expected 9 code sections, found {len(code)}')
    for section in code:
        unmatched = nonabsolute_differences(image, moved, game, built, section)
        if unmatched:
            other = sum(not relative for _, relative in unmatched)
            print(f'direct: {section.name} has {len(unmatched)} differing bytes outside absolute relocations, '
                  f'{other} outside all fixups, first {hexa(unmatched[0][0])}, last {hexa(unmatched[-1][0])}')
            fail(f'{section.name}: unexpected difference outside absolute relocations at {hexa(unmatched[0][0])}')


def check_data(image, moved, game, built):
    data = next(s for s in game.sections if s.name == '.data')
    differences = nonabsolute_differences(image, moved, game, built, data)
    if differences:
        fail(f'.data: unexpected difference outside absolute relocations at {hexa(differences[0][0])}')
    # Check the two pointers in the unowned data that segments.py writes.
    for field in (0x4222d0, 0x425b8c):
        if not image.fields.get(field - moved):
            fail(f'{hexa(field)}: missing pointer relocation')
    if built.read(0x4222d0, 4) != game.read(0x4222d0, 4):
        fail('expected the pointer into the preceding unit data')
    empty, = struct.unpack('<I', built.read(0x425b8c, 4))
    if empty != readonly.BUILTINS[segments.EMPTY] or built.read(empty, 1) != b'\0':
        fail('expected a pointer to the empty string in .rdata')


def check_readonly(image, moved, table):
    # The block-local IDCT factors have no public map entry. The two
    # DirectSound aliases must both resolve at their shared address.
    rows = [r for r in table if readonly.START <= r.address < 0x4162ac and
            r.name != '?factors@?1??mpv_idct_scale_init@@9@9']
    found = addresses(image, moved, rows, functions=False)
    if len(found) != 609 or sum(map(len, found.values())) != len(rows):
        fail(f'expected 609 distinct named addresses in .rdata, found {len(found)}')
    print(f'direct: {len(found)} named read-only addresses match')


def check_functions(image, moved, expected):
    groups = addresses(image, moved, expected)
    missing = {row.name for row in expected} - {name for aliases in groups.values() for name in aliases}
    if missing:
        fail(f'{min(missing)}: missing function in the map')
    return groups


def check_wine(image, moved, game, built):
    """Check the debug link, including the three references to the data
    that trades places with the PE debug directory."""
    if executable.write(*imagebld.prepare(image, game.data)) != built.data:
        fail('XBE differs from the normal image builder output for this PE')
    if game.base != built.base or game.sections != built.sections or len(game.data) != len(built.data):
        fail('section layout differs')
    if game.data[0x13c:0x140] != built.data[0x13c:0x140]:
        fail('linked base differs')
    directory = readonly.WINE_DEBUG
    codeview = 0x41607c
    if image.directories[imagebld.IMAGE_DIRECTORY_ENTRY_DEBUG] != (directory - moved, 28):
        fail('expected one CodeView directory after the literal pool')
    time, = struct.unpack_from('<I', image.data, image.header + 8)
    rva = codeview - moved - image.base
    expected = {directory: struct.pack('<7I', 0, time, 0, 2, 64, rva, rva),
                linkdata.DEBUG: game.read(directory, 28)}
    # LINK increments the PDB age when reusing a GUID. Preserve RSDS and the path.
    identity = built.read(codeview + 4, 20)
    if not identity or not any(identity[:16]) or not any(identity[16:]):
        fail('missing PDB identity')
    expected[codeview + 4] = identity
    for field, target in ((0x379bfc, 0x415ea0), (0x379e78, 0x415eac), (0x379e63, 0x415eb8)):
        if not image.fields.get(field - moved) or game.read(field, 4) != struct.pack('<I', target):
            fail(f'{hexa(field)}: expected a reference to {hexa(target)}')
        expected[field] = struct.pack('<I', linkdata.DEBUG + target - directory)
    for section in game.sections:
        start, end = section.start, section.start + section.size
        for at, data in sorted(expected.items()):
            if start <= at < end:
                if game.read(start, at - start) != built.read(start, at - start):
                    fail(f'{section.name}: unexpected difference before {hexa(at)}')
                if built.read(at, len(data)) != data:
                    fail(f'{section.name}: incorrect debug link data at {hexa(at)}')
                start = at + len(data)
        if game.read(start, end - start) != built.read(start, end - start):
            fail(f'{section.name}: unexpected difference after {hexa(start)}')


def check_link(image, game, built):
    """The link must reproduce the file through the regular image builder."""
    if executable.write(*imagebld.prepare(image, game.data)) != built.data:
        fail('XBE differs from the normal image builder output for this PE')
    for offset, name in ((0x13c, 'linked base'), (0x140, 'PE image size'), (0x144, 'PE checksum')):
        expected, = struct.unpack_from('<I', game.data, offset)
        actual, = struct.unpack_from('<I', built.data, offset)
        if actual != expected:
            fail(f'{name} differs at {hexa(offset)}')
    compare(game, built)


def compare(game, built):
    """Compare all section records and their complete contents at load time."""
    if game.base != built.base or game.sections != built.sections:
        fail('section order, addresses, extents, file offsets or flags differ')
    for section in game.sections:
        ours = built.read(section.start, section.size)
        theirs = game.read(section.start, section.size)
        if ours != theirs:
            offset = next(j for j in range(section.size) if ours[j] != theirs[j])
            fail(f'{section.name} differs at {hexa(section.start + offset)}')
    # check_link compares the three PE fields at 0x13c.
    if any(built.data[4:0x104]):
        fail('expected a blank signature')
    if len(game.data) != len(built.data):
        fail('file sizes differ')
    for start, end in [(0, 4), (0x104, 0x13c), (0x148, len(game.data))]:
        if game.data[start:end] != built.data[start:end]:
            offset = next(j for j in range(start, end) if game.data[j] != built.data[j])
            fail(f'file differs at {hexa(offset)}')


def check_file(image, moved, table, game, built, driver):
    """Compare the sections, and then every byte of the file.

    A LINK under Wine writes debug data of its own. Check that and end there."""
    changed = sections(game, built)
    check_readonly(image, moved, table)
    check_code(image, moved, game, built)
    check_data(image, moved, game, built)
    for name, count in changed.items():
        print(f'direct: {name} differs in {count:,} bytes')
    if driver.startswith(b'wine '):
        check_wine(image, moved, game, built)
        print('direct: checked the Wine debug directory, PDB record and three relocated references')
        return
    if changed:
        fail(f'{sum(changed.values()):,} loaded bytes differ')
    check_link(image, game, built)
    print(f'direct: all {len(built.sections)} sections match byte for byte at their retail addresses')
    print('direct: every file byte outside the 256-byte signature matches')


def check():
    image = Image(OUT / 'default.exe', OUT / 'default.map')
    built, game = Xbe(OUT / 'default.xbe'), Xbe('orig/default.xbe')
    setup.released(game.data, 'orig/default.xbe')
    moved = built.sections[0].start - image.sections[0].start
    table = symbols()
    groups = check_functions(image, moved, function_rows(table, code_ranges()))
    if len(groups) != 10417:
        fail(f'expected 10417 distinct named functions, found {len(groups)}')
    print(f'direct: {len(groups):,} named function addresses match')
    # Check named variables in the separate library sections, including merged globals.
    # The shared .data ranges get their own checks below.
    libraries = [s for s in game.sections if s.name not in ('.text', '.rdata', '.data')]
    variables = [row for row in table if any(s.start <= row.address < s.start + s.size for s in libraries)]
    ordered = addresses(image, moved, variables, functions=False)
    if len(ordered) != 221:
        fail(f'expected 221 library data addresses, found {len(ordered)}')
    print(f'direct: {len(ordered)} library data addresses match')
    # Startup tables, initialized SDK data and the first zero-filled group.
    shared = [row for row in table if 0x4162c0 <= row.address < sdkorder.ENDS['.ad']
              or 0x45b740 <= row.address < sdkorder.ENDS['.wbss']]
    placed = addresses(image, moved, shared, functions=False)
    if len(placed) != len(shared) or len(placed) != 437:
        fail(f'expected 437 named addresses in .data, found {len(placed)}')
    print(f'direct: {len(placed)} startup and SDK addresses in .data match')
    initialized = [row for row in table if sdkorder.ENDS['.ad'] <= row.address < 0x45b740]
    locations = addresses(image, moved, initialized, functions=False)
    if len(locations) != len(initialized) or len(locations) != 2714:
        fail(f'expected 2714 initialized data addresses, found {len(locations)}')
    print(f'direct: {len(locations):,} initialized data addresses match')
    # Check the original names against the map, including the interior
    # assembly label. A missing name must not silently lower the count.
    expected = {v.name for v in segments.variables() if v.zeroed} | {'units', 'player_part_11_point'}
    globals_placed = addresses(image, moved, [r for r in table if r.name in expected], functions=False)
    if len(globals_placed) != len(expected) or len(globals_placed) != 2574:
        fail(f'expected 2574 zero-filled data addresses, found {len(globals_placed)}')
    print(f'direct: {len(globals_placed):,} zero-filled data addresses match')
    check_file(image, moved, table, game, built, content(OUT / 'driver'))


if __name__ == '__main__':
    if sys.argv[1:] == ['link']:
        build()
    elif sys.argv[1:] == ['check']:
        check()
    else:
        fail('expected link or check')
