"""COFF inputs that the link takes besides the compiled objects."""

import struct
import tomllib

import coff
import imagebld
from config import CONFIG, content, fail, hexa

# The PE debug directory occupies this address in the Xbox image.
DEBUG = 0x3e1670


def kernel_exports(path):
    """Map each import symbol to its ordinal with the high bit set."""
    exports = {}
    for line in content(path).decode().splitlines():
        words = line.split()
        if len(words) >= 3 and words[2] == 'NONAME':
            key = words[0] if words[0].startswith('@') else '_' + words[0]
            name = '__imp_' + key
            ordinal = 0x80000000 | int(words[1][1:])
            if name in exports or ordinal in exports.values():
                fail(f'{path}: duplicate import name or ordinal for {key}')
            exports[name] = ordinal
    return exports


def imports(obj, exports, slots):
    """Short imports leave the order of the import address table up to the
    library search. Generate long-form COFF imports from the same .def file in
    slot order.
    """
    table = bytearray()
    if not slots:
        fail('empty kernel import table')
    labels = []
    for name in slots:
        if name not in exports:
            fail(f'{name}: unknown kernel import')
        labels.append((name, len(table), False, True))
        table.extend(struct.pack('<I', exports[name]))
    table.extend(bytes(4))
    flags = 0xc0300040
    obj.add('.idata$2', flags, bytes(20), [('__IMPORT_DESCRIPTOR_xboxkrnl', 0, False, True)],
            [(0, '__IMPORT_DESCRIPTOR_lookup', coff.DIR32NB), (12, '__IMPORT_DESCRIPTOR_name', coff.DIR32NB),
             (16, slots[0], coff.DIR32NB)])
    obj.add('.idata$3', flags, bytes(20), [('__NULL_IMPORT_DESCRIPTOR', 0, False, True)])
    obj.add('.idata$4', flags, table, [('__IMPORT_DESCRIPTOR_lookup', 0, False, True)])
    obj.add('.idata$5', flags, table, labels)
    obj.add('.idata$6', flags, b'xboxkrnl.exe\0\0', [('__IMPORT_DESCRIPTOR_name', 0, False, True)])


def debug_records(game, codeview):
    """Rebuild the two CodeView records using the original PDB identity
    and the link time already used by imagebld. LINK supplies both RVAs."""
    pe = tomllib.loads(content(CONFIG / 'xbe.toml').decode())['pe']
    time = imagebld.fact(game.data, pe['time'], 'pe.time')
    guid = imagebld.fact(game.data, pe['pdb_id'], 'pe.pdb_id')
    pdb = b'RSDS' + guid + struct.pack('<I', 1) + imagebld.fact(game.data, pe['pdb_path'], 'pe.pdb_path') + b'\0'
    directory = bytes(4) + time + struct.pack('<5I', 0, 2, len(pdb), 0, 0)
    return {DEBUG: directory, codeview: pdb}


def table(game, start, end):
    """Read whole, aligned words of supplemental data from a stored section."""
    section, size = game.section_of(start), end - start
    if size <= 0 or start % 4 or size % 4 or not section or section.name not in ('.rdata', '.data'):
        fail(f'{hexa(start)}: expected whole words of .rdata or .data')
    if end > section.start + min(section.size, section.stored):
        fail(f'{hexa(start)}: the range runs past the stored data')
    return game.read(start, size)


def stub(size):
    """A DOS stub of this size, which decides the RVA of the first section."""
    data = bytearray(size)
    struct.pack_into('<2s13H', data, 0, b'MZ', len(data), 1, 0, 4, 0, 65535, 0, 0xb8, 0, 0, 0, 64, 0)
    data[64:69] = b'\xb8\x01\x4c\xcd\x21'  # DOS exit with status 1
    return data
