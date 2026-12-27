"""Order native SDK variables before LINK merges their data with code."""

from pathlib import Path

import codeview
import coff
from config import fail, macros
from data import quoted
from image import spelled

# MSVC emits these COMDATs with the throw expressions in libcpmt/string.cpp.
# Each descriptor has a vtable pointer, a spare word and a terminated name.
DESCRIPTORS = {'??_R0?AVexception@@@8': (0x45aa58, 24),
               '??_R0?AVlogic_error@std@@@8': (0x45aa70, 30),
               '??_R0?AVlength_error@std@@@8': (0x45aa90, 31),
               '??_R0?AVout_of_range@std@@@8': (0x45b704, 31)}
# In the merged sections these initializers follow the last named function
# from the same object. Give the otherwise repeated $E names unique numbers.
INITIALIZERS = {'sdk/dsound/memory.cpp': ('1', 'dsound_copy_format'),
                'sdk/dsound/heap.cpp': ('2', 'CMcpxSgeHeap::UnmapBuffer'),
                'sdk/xpp/mu/device.cpp': ('3', 'mu_create_device')}
# Start of the next group after each table.
ENDS = {'.ad': 0x41bad4, '.wbss': 0x479f60,
        'DSOUNDRD': 0x396ebc, '.XPP_RW': 0x3d97bc, 'XNET_RD': 0x3c1558, 'XON_RD': 0xdc2c8c}
GROUPS = {'DSOUNDRW': 'DSOUNDRD', 'DSOUNDZI': 'DSOUNDRD', 'DSOUNDRD': 'DSOUNDRD',
          '.XPP_RW': '.XPP_RW', 'XNET_RD': 'XNET_RD', 'XON_RD': 'XON_RD'}
# The two dwWords definitions fold. The guards and fence counter are distinct.
PRIVATE = {'?dwCount@?1??SynchronizeFrontEnd': 0x396c44, '?dwWords@?1??ResetProcessors': 0x3965d0,
           '?dwWords@?1??InitializeSetupEngine': 0x3965d0, '?$S1@?1??ResetProcessors': 0x396da0,
           '?$S1@?1??InitializeSetupEngine': 0x396eb8}
# File-local zero-initialized storage in ADX and Sofdec, in retail order.
LOCALS = {'mwsnd_direct_sound': 0x45f2a0, 'unread_45f2a4': 0x45f2a4, 'mwsnd_ctrl3d': 0x45f2a8,
          'sfd_kept_pool': 0x45fe58, 'sfd_kept_frames': 0x471ec0, 'sfd_mpv_work': 0x45fea0,
          'sfd_kept_user_data_base': 0x45fe98, 'sfd_kept_user_data_size': 0x471ec8,
          'sfd_kept_sizes': 0x471ecc, 'sfd_kept_user_data_count': 0x471ef0,
          'sfd_sjmem_uuid': 0x4737e4, 'sfd_sjrbf_uuid': 0x4737e8, 'mpv_last_checked': 0x473a00,
          'mpv_handle_count': 0x473a5c, 'mpv_handles': 0x473a60, 'mps_last_checked': 0x473b58,
          'mpv_idct_constants': 0x475510, 'mpv_dct_version': 0x475578, 'mpv_shared': 0x4797cc}
# The four empty helper objects occupy otherwise unused alignment space.
HELPERS = {'contiguous_bytes_link': 0x396c54, 'pool_bytes_link': 0x396c55,
           'slop_used_bytes_link': 0x396c56, 'slop_bytes_link': 0x396c57}
LITERALS = {('sdk/sofdec/mwsfd/player.c', '??_C@_04KDPJLEDB@TYPE?$AA@'): ('D3D_B', 0x3d4bf0),
            ('sdk/dsound/hrtf.cpp', '__real@43ab0000'): ('DSOUNDRD', 0x383e6c),
            ('sdk/dsound/reverb.cpp', '__real@4b000000'): ('DSOUNDRD', 0x396518),
            ('sdk/dsound/reverb.cpp', '__real@47800000'): ('DSOUNDRD', 0x39651c),
            ('sdk/xnet/time.cpp', '??_C@_02EOKCHOPI@T?3?$AA@'): ('XNET_RD', 0x3c144c),
            ('sdk/adx/svm.c', '??_C@_07NBCGADJA@Unknown?$AA@'): ('XNET_RD', 0x3c1450)}


# LINK would fold these names into other copies of the same literal.
COPIES = {
    ('sdk/dsound/reverb.cpp', '__real@47800000'): '$DSOUND',
    ('sdk/adx/adx_header.c', '__real@46000000'): '$ADX',
    ('sdk/xapi/update.c', '??_C@_0P@PPFCKJAD@?2Device?2Cdrom0?$AA@'): '$UPDATE',
    ('sdk/adx/adxenc.c', '??_C@_06BLFCJOLK@?$CIc?$CJCRI?$AA@'): '$ADXENC',
}


def renamed(source, name):
    """Translate a name from the compiler listing to its spelling in the link map."""
    if source in INITIALIZERS and name in ('_$E1', '_$E3'):
        return name + INITIALIZERS[source][0]
    return name + COPIES.get((source, name), '')


def online_texts():
    """Index generated string macros by their C spelling. Match compiler
    literals to them including escapes, without consulting an executable."""
    files, texts = {}, {}
    for row in macros():
        if row.kind != 'text' or not 0xdc1780 <= row.address < ENDS['XON_RD']:
            continue
        if row.source not in files:
            path = Path('build/gen') / Path(row.source).with_suffix('') / 'text.inc'
            files[row.source] = dict(line.split(' ', 2)[1:] for line in path.read_text().splitlines())
        value = files[row.source][row.name]
        if texts.setdefault(value, row.address) != row.address:
            fail(f'{row.source}: two places for {row.name}')
    return texts


def spaces(table, texts):
    addresses = set(table.values()) | set(PRIVATE.values()) | set(HELPERS.values()) | set(ENDS.values())
    addresses.update(address for _, address in LITERALS.values())
    addresses.update(texts.values())
    addresses.update(LOCALS.values())
    addresses.add(0x418368)  # Unassigned data listed in layout.txt.
    ordered = sorted(addresses)
    return {a: b - a for a, b in zip(ordered, ordered[1:])}


def runtime(source, obj, table):
    """Keep each CRT contribution together, including any private labels.
    The cookie and table that follows it have different internal alignment
    in seccinit.c. Give them separate contributions."""
    for number, section in obj.sections.items():
        if section.name != '.data' or not section.size:
            continue
        entries = obj.symbols[number][1:]
        if section.flags & coff.COMDAT:
            if entries and entries[0].name in DESCRIPTORS:
                address, size = DESCRIPTORS[entries[0].name]
                if len(entries) != 1 or entries[0].value or section.size != size or section.count != 1:
                    fail(f'{source}: invalid type descriptor {entries[0].name}')
                # On equal sizes, LINK keeps the native definition ahead
                # of the copies that LTCG emits in plain .data.
                obj.select(number, coff.IMAGE_COMDAT_SELECT_LARGEST)
                obj.subsection(number, f'.data${address:08x}')
            continue
        if source == 'sdk/libcmt/security/seccinit.c':
            cookie, values = sorted(entries, key=lambda s: s.value)
            return obj.divide({number: [(cookie, 4, '.ad$0041ccd8', 4, 0xc0100040),
                                        (values, 292, '.ad$0041ccdc', 292, 0xc0100040)]})
        local = {'_round_down_cw': 0x41bad4, '_round_up_cw': 0x41bae0}
        starts = {address - s.value for s in entries
                  if (address := local.get(s.name, table.get(spelled(s.name)))) is not None}
        if len(starts) != 1:
            continue
        start, = starts
        if 0x41bad4 <= start < 0x41ce00 or start == 0x43d1a0:
            obj.subsection(number, f'.ad${start:08x}')
        elif start == 0x45b724:
            obj.subsection(number, '.data$0045b724')
    return obj.data


def order(source, obj, table, space, texts):
    if not source.startswith('sdk/') or source.endswith('.asm'):
        return obj.data
    parts, debug = {}, None
    for number, section in obj.sections.items():
        if section.flags & coff.CODE or not section.size:
            continue
        group = GROUPS.get(section.name)
        # Xbox and middleware globals precede the C runtime in .data.
        # Keep the CRT's native and assembly tables in their own groups.
        if section.name == '.data' and not section.flags & coff.COMDAT:
            addresses = [table.get(spelled(s.name), 0) for s in obj.symbols[number][1:]]
            if addresses and all(0x416390 <= a < ENDS['.ad'] for a in addresses):
                group = '.ad'
        if section.name == '.bss':
            group = '.wbss'
        entries = []
        for symbol in sorted(obj.symbols[number][1:], key=lambda s: s.value):
            name = spelled(symbol.name)
            literal = LITERALS.get((source, symbol.name))
            if symbol.name.startswith('??_C@') and (group == 'XON_RD' or source.startswith('sdk/adx/')):
                value = quoted(obj.data[section.offset:section.offset + section.size - 1])
                if value in texts:
                    literal = 'XON_RD', texts[value]
            if literal:
                group, address = literal
                alternate = renamed(source, symbol.name)
                if alternate != symbol.name:
                    obj.rename(symbol, alternate)
                length = section.size
            elif not group or symbol.name.startswith('??_C@'):
                continue
            elif section.flags & coff.COMDAT:
                address = PRIVATE.get(symbol.name.split('@CMcpx')[0])
                length = section.size
            else:
                if debug is None:
                    debug = codeview.Debug(Path('build/probe') / (source + '.obj'))
                if symbol.name not in debug.variables:
                    fail(f'{source}: no type record for {symbol.name}')
                length = debug.size(debug.variables[symbol.name].type)
                address = LOCALS.get(name, HELPERS.get(name, table.get(name)))
            # Zero-filled storage includes larger reserved regions between
            # the ADX and Sofdec globals. Other groups need only alignment.
            if address not in space or (group != '.wbss' and space[address] > length + 16):
                fail(f'{source}: unexpected gap after {name} at {address}')
            flags = 0xc0100040 if group in ('.XPP_RW', '.ad') else 0x40100040
            if group == '.wbss':
                flags = 0xc0100080
            entries.append((symbol, length, f'{group}${address:08x}', space[address], flags))
        if entries:
            parts[number] = entries
    return obj.divide(parts) if parts else obj.data
