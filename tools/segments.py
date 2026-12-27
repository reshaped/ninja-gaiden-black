"""Order initialized and zero-filled storage before the link.

    python3 tools/segments.py DIRECTORY GAME

symbols.txt supplies the addresses. Compiler probes identify the source file,
linker name and size of each definition. In generated copies of the sources,
place definitions in sorted subsections. Keep the game code under /GL,
including functions that use these variables.

Read the ranges that no source claims from GAME and include them in storage.inc.
"""

import os
import re
import struct
import sys
from collections import defaultdict
from pathlib import Path
from typing import NamedTuple

import codeview
import d3d
import linkdata
import readonly
import sdkorder
from config import content, disc_ranges, fail, hexa, save, splits, symbols
from image import spelled
from xbe import Xbe

INITIAL = (0x41ce00, 0x45b724)
# The default build uses /INCLUDE to keep these calling conventions.
# Leave out the four unused pointer initializers.
TAKERS = {'vector_constructor_iterator_taker', 'focus_states_set_taker',
          'caster_states_set_taker', 'results_state_set_taker'}
# Compiler key for the pooled empty string referenced by a pointer in unowned data.
EMPTY = '??_C@_00CNPNBAHC@?$AA@'
WORD_ALIGNED = {'ocp2_handlers', 'piece_tint', 'echo_copies', 'unread_452934'}

# LINK puts function-local statics in plain .bss.
EARLY = (0x479f60, 0xc0ebc8)
LATE = (0xc0ec24, 0xdba5fc)
# MSVC widens reads of standalone shorts. Put mark_box_current,
# map_current and current_index two bytes into the preceding section
# so it uses 16-bit loads. LINK keeps each pair in input order.
PAIR_TAILS = {0xdb932c, 0xdb9ac2, 0xdb9c70}
# An external label on the first byte forces a word load. Keep stores and
# other uses on the C name so LTCG can still see the definition.
WORD_READS = {
    'src/character/action_move.cpp': {
        'moving_index': ('if (face_point_of(moving_index,', 'if (!face_point_of(moving_index,',
                         'mark_trail_clear(moving_index)'),
    },
    'src/character/turn.cpp': {
        'moving_index': ('aim_point_of(moving_index,', 'face_point_of(moving_index,'),
    },
    'src/menu/inventory_cursor.cpp': {
        name: (f'count = {name};',) for name in ('inventory_slot_0_count', 'inventory_slot_1_count',
                                                'inventory_slot_7_count')
    },
    'src/scene/scene.cpp': {
        'scene_wait_operand': ('stage_files_found(scene_wait_operand)', 'number = scene_wait_operand;'),
        'scene_wait_kind': ('kind = scene_wait_kind;',),
    },
}
WORDS = {name for reads in WORD_READS.values() for name in reads}
UNITS = 'src/unit/units.asm'
ITERATOR = 'sdk/libcmt/cxx/vector_constructor_iterator.cpp'
DEFINITION = re.compile(r'^(?!extern )(?:[\w:<>]+ +)+(?:\**|\(\*)(\w+)\b')


def segment(address):
    if address in PAIR_TAILS:
        address -= 2
    if address < INITIAL[0]:
        group = '.ard'
    elif address < INITIAL[1]:
        group = '.ad' if address < 0x4529f0 else '.data'
    else:
        group = '.zbss' if address < LATE[0] else '.bss'
    return f'{group}${address:08x}'


class Variable(NamedTuple):
    address: int
    size: int
    name: str
    key: str
    source: str

    @property
    def zeroed(self):
        return self.address >= EARLY[0]

    @property
    def constant(self):
        return self.address < INITIAL[0]

    def assembly(self):
        if not self.zeroed:
            return False
        # Keep small game globals in LTCG where it can eliminate
        # redundant stores. Most 2-byte globals need a native definition
        # to stop the compiler widening their loads.
        if self.source.endswith('.c'):
            if self.size == 2:
                return self.address not in PAIR_TAILS and self.name not in WORDS and self.name not in (
                    'scene_current', 'scene_wait_action', 'event_entry_selected')
            return self.source.startswith('sdk/') or self.size > 4
        # C++ shorts and vectors can have stricter section alignment.
        return (self.size == 2 and self.address % 4 == 2 or
                self.address == 0x918618 or 0xbb66a8 <= self.address <= 0xbb6808)


def handled(source):
    return source.startswith(('src/', 'sdk/d3d8/')) or source == ITERATOR


def variables():
    table = {r.name: r.address for r in symbols()
             if readonly.TABLES <= r.address < readonly.POOL or r.name in readonly.POOLED or
             INITIAL[0] <= r.address < INITIAL[1] or EARLY[0] <= r.address < EARLY[1] or
             LATE[0] <= r.address < LATE[1]}
    # Each pair of assembly labels shares one allocation.
    for name in ('units', 'player_part_11_point', 'hori_dial_help', 'hori_dial_points'):
        del table[name]
    found = {}
    for source in splits():
        if not (source.endswith('.c') or source.endswith('.cpp') and handled(source)):
            continue
        debug = codeview.Debug(Path('build/probe') / (source + '.obj'))
        for key, variable in debug.variables.items():
            if not variable.defined or (name := spelled(key)) not in table:
                continue
            address = table[name]
            if address in found:
                fail(f'{source}: two definitions at {hexa(address)}')
            if source.endswith('.c') and key in debug.section:
                fail(f'{source}: {key} is no longer a common')
            found[address] = Variable(address, debug.size(variable.type), name, key, source)
    missing = table.keys() - {v.name for v in found.values()}
    if missing:
        fail('missing variable definitions: ' + ', '.join(sorted(missing)))
    return sorted(found.values())


# The copy constructor calls the same overload through a linker alias.
STRING_METHOD = '@?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAEAAV12@ABV12@II@Z'
ASSIGN = '?assign' + STRING_METHOD
ASSIGN_COPY = '?_Assign_copy' + STRING_METHOD


def with_aliases(table):
    """Verify each extra label at the address of the definition it names."""
    for row in table:
        yield row
        if row.name == ASSIGN:
            yield row._replace(name=ASSIGN_COPY)
        if row.name in WORDS:
            yield row._replace(name=row.name + '_word')


def prelude(entries):
    """Introduce the section names once, in the first /GL input. Changes
    to their count affect register allocation with a period of 64. Empty
    segment declarations contribute no bytes to the linked image."""
    # The first declaration also selects initialized versus zeroed
    # storage. Declaring everything with bss_seg loses initial values.
    lines = []
    constants = [segment(v.address) for v in entries if v.constant and v.address < readonly.POOL]
    if constants:
        constants.append(segment(readonly.ITEM_NAMES))
        constants.extend(f'.constpad${i}' for i in range(-len(constants) % 64))
        lines.extend(f'#pragma const_seg("{name}")\n' for name in constants)
        lines.append('#pragma const_seg()\n')
    for kind, zeroed in [('data', False), ('bss', True)]:
        names = [segment(v.address) for v in entries if not v.constant and v.zeroed == zeroed and not v.assembly()]
        if names:
            names = list(dict.fromkeys(names))
            names.extend(f'.{kind}pad${i}' for i in range(-len(names) % 64))
            lines.extend(f'#pragma {kind}_seg("{name}")\n' for name in names)
            lines.append(f'#pragma {kind}_seg()\n')
    return ''.join(lines)


# LINK folds these file-local callbacks into the empty function at 0x1a4580.
# Any one can become the representative, which /ORDER must be able to name.
CALLBACKS = {
    'src/sound/system.cpp': 'adxt_error_ignore',
    'src/game/attract.cpp': 'attract_turn_nothing',
    'src/stage/piece.cpp': 'piece_handler_none',
    'src/stage/piece/bubbles.cpp': 'bubbles_handler_none',
    'src/stage/piece/flakes.cpp': 'flake_handler_none',
}


def string_header(text):
    """Hide just the copy constructor's call to assign from /LTCG.
    This lets the compiler emit the two logic_error constructors before
    string::_Copy. LINK resolves the call to the same thiscall function.
    """
    ctor = 'basic_string(const _Myt& _Right)\n'
    call = 'assign(_Right, 0, npos);'
    # The body is the first block after the declaration. It holds no other block.
    start = text.find(ctor)
    opened = text.find('{', start)
    closed = text.find('}', opened)
    body = text[opened:closed]
    if text.count(ctor) != 1 or opened < 0 or closed < 0 or '{' in body[1:] or body.count(call) != 1:
        fail('xstring: expected one string copy constructor with one assign call in its body')
    declaration = '_Myt& _Assign_copy(const _Myt&, size_type, size_type);\n\t'
    text = text[:start] + declaration + text[start:opened] + body.replace(call, '_Assign_copy(_Right, 0, npos);') + text[closed:]
    return text + f'\n#pragma comment(linker, "/alternatename:{ASSIGN_COPY}={ASSIGN}")\n'


def handler_order(source, text):
    """Give both list instantiations the same dependency before /LTCG.
    Their _Incsize handlers fold together. The compiler visits even a
    discarded call before emitting the caller's private .text$x and .xdata$x
    contributions, which LINK cannot name in /ORDER.
    """
    if source in CALLBACKS:
        declaration = f'void {CALLBACKS[source]}('
        if text.count('static ' + declaration) != 1:
            fail(f'{source}: expected one static definition of {CALLBACKS[source]}')
        text = text.replace('static ' + declaration, declaration)
    if source not in ('src/ui/draw_list.cpp', 'src/render/vertex_buffer_pool.cpp'):
        return text
    if text.count('#include <list>') != 1:
        fail(f'{source}: expected one list include')
    # The discarded call in string::_Copy delays it until the last
    # logic_error copy is available for folding. score_panel_flush falls
    # between that copy and unlocks_from_other_title in the compiler's
    # traversal. Limit _TRY_BEGIN to xstring and _THROW to list.
    return text.replace('#include <list>', """#include <functional>
#include <memory>
#include <exception>
void score_panel_flush(void);
#pragma push_macro("_TRY_BEGIN")
#undef _TRY_BEGIN
#define _TRY_BEGIN if (0) ::score_panel_flush(); try {
#include <stdexcept>
#pragma pop_macro("_TRY_BEGIN")
void unlocks_from_other_title(void);
#pragma push_macro("_THROW")
#undef _THROW
#define _THROW(x, y) if (0) ::unlocks_from_other_title(); else throw x(y)
#include <list>
#pragma pop_macro("_THROW")""")


def directives(source, text, table, prefix=''):
    const = {k: v for k, v in table.items() if v.constant}
    table = {k: v for k, v in table.items() if not v.constant}
    lines = [prefix]
    for name, uses in sorted(WORD_READS.get(source, {}).items()):
        lines.append(f'extern "C" unsigned short {name}_word;\n')
        for use in uses:
            if text.count(use) != 1:
                fail(f'{source}: expected one use of {use}')
            text = text.replace(use, use.replace(name, name + '_word'))
    # Alignment must appear on the first declaration, before the header.
    if source.endswith('.c'):
        for line in text.splitlines():
            match = DEFINITION.match(line)
            if match and match[1] in table and table[match[1]].size == 2:
                lines.append('extern __declspec(align(2)) ' + line + '\n')
    if 'piece_tint' in table:
        lines.append('struct PieceTint;\nextern __declspec(align(4)) PieceTint piece_tint;\n')
    # Put online_state_before and its initialization guard ahead of
    # the other local statics in plain .bss.
    if source == 'src/online/logon_screen.cpp':
        step = 'int logon_screen_step(void)'
        if text.count(step) != 1:
            fail(f'{source}: expected one logon_screen_step')
        text = text.replace(step, '#pragma bss_seg(".zbss$00c0ebc8")\n' + step)
    lines.append(f'#line 1 "{source}"\n')
    seen = set()
    pending = None
    for i, line in enumerate(text.splitlines(keepends=True), 1):
        m = DEFINITION.match(line)
        if m and m[1] in TAKERS:
            if line.strip() != f'void *{m[1]} = (void *){m[1].removesuffix("_taker")};':
                fail(f'{source}:{i}: unexpected initializer for {m[1]}')
            line = f'extern void *{m[1]};\n'
        if m and (name := m[1]) in table:
            if pending or name in seen:
                fail(f'{source}:{i}: ambiguous definition of {name}')
            seen.add(name)
            variable = table[name]
            if variable.assembly():
                # Only uninitialized definitions and the explicitly zeroed
                # waypoint arrays can move to uninitialized assembly storage.
                declaration = line.partition(';')[0]
                if ';' not in line or '=' in declaration and not declaration.endswith(' = {0}'):
                    fail(f'{source}:{i}: expected zero storage for {name}')
                lines.append('extern ' + line.replace(' = {0};', ';', 1))
                continue
            if name == 'unused_strings':
                # Named storage makes the stock constructor zero all four
                # members again. BSS already supplies those zeros.
                lines.append('namespace std { template<> deque<string>::deque() {} }\n')
            if source.endswith('.c') and variable.size == 2:
                line = '__declspec(align(2)) ' + line
            if name in WORD_ALIGNED:
                line = '__declspec(align(4)) ' + line
            pending = name
            group = segment(variable.address)
            # Explicit zero initializers can use data_seg. Uninitialized
            # definitions use bss_seg. Both belong in the same order.
            if not source.endswith('.c') and name != 'unused_strings':
                lines.append(f'#pragma data_seg("{group}")\n')
            lines.append(f'#pragma bss_seg("{group}")\n#line {i} "{source}"\n')
        lines.append(line)
        if pending and ';' in line:
            lines.append(f'#pragma data_seg()\n#pragma bss_seg()\n#line {i + 1} "{source}"\n')
            pending = None
    if pending or table.keys() - seen:
        fail(f'{source}: unterminated or missing definitions: {pending or sorted(table.keys() - seen)}')
    return readonly.directives(source, ''.join(lines), const)


def block(name, body, kind='BSS'):
    return f"{name} segment byte public '{kind}'\n{body}\n{name} ends\n"


def unowned(game, ranges):
    """Emit assembly for initialized data that no source defines. Pointers
    within each range refer to that same range or to the pooled empty string.
    """
    lines = []
    for start, end, pointers in ranges:
        label, words = f'unowned_{start:08x}', []
        data = linkdata.table(game, start, end)
        for at, (word,) in zip(range(start, end, 4), struct.iter_unpack('<I', data)):
            if at not in pointers:
                words.append(f'    dd 0{word:08x}h')
            elif start <= word < end:
                words.append(f'    dd offset {label} + {word - start}')
            elif at == 0x425b8c and word == readonly.BUILTINS[EMPTY] and game.read(word, 1) == b'\0':
                lines.append(f'    extrn {EMPTY}:byte\n')
                words.append(f'    dd offset {EMPTY}')
            else:
                fail(f'{hexa(at)}: a pointer that has no name here')
        lines.append(block(f'.ad${start:08x}', f'{label} label dword\n' + '\n'.join(words), 'DATA'))
    return ''.join(lines)


def storage(entries, ranges=()):
    """Add each gap to the preceding contribution. Keep the units allocation
    intact, including its interior public label.
    """
    lines = []
    sizes = {0x4b4e50: 0xa0000}
    if any(not v.zeroed for v in entries):
        # The dial comes from hori_dial.asm, and the rest from unowned().
        sizes[0x43d1a0] = 128
        sizes.update(sdkorder.DESCRIPTORS.values())
        sizes.update((r.start, r.end - r.start) for r in ranges if INITIAL[0] <= r.start < INITIAL[1])
    for variable in entries:
        if variable.constant:
            continue
        x, n, _, key, _ = variable
        if n <= 0 or x in sizes:
            fail(f'invalid allocation at {hexa(x)}')
        # The compiler pads a one-byte head before the aligned short.
        sizes[x] = 2 if x + 2 in PAIR_TAILS and n == 1 else n
        if variable.name in WORDS:
            lines.append(block(segment(x), f'    public {key}_word\n{key}_word label word'))
        if variable.assembly():
            lines.append(block(segment(x), f'    public {key}\n{key} db {n} dup(?)'))
    groups = [(EARLY, 'BSS'), (LATE, 'BSS')]
    if 0x43d1a0 in sizes:
        groups.append((INITIAL, 'DATA'))
    for (start, end), kind in groups:
        ordered = sorted(x for x in sizes if start <= x < end) + [end]
        if ordered[0] != start:
            fail(f'expected storage starting at {hexa(start)}')
        for a, b in zip(ordered, ordered[1:]):
            gap = b - a - sizes[a]
            if gap < 0:
                fail(f'overlapping storage at {hexa(b)}')
            if gap:
                value = '?' if kind == 'BSS' else '0'
                lines.append(block(segment(a) + 'z', f'    db {gap} dup({value})', kind))
    return ''.join(lines)


def update(path, text):
    data = text.encode('latin-1')
    if not path.is_file() or content(path) != data:
        save(path, data)


def main(directory, game):
    header = Path(os.environ.get('MSVC', 'tools/msvc71')) / 'Include' / 'xstring'
    text = content(header).decode('latin-1').replace('\r\n', '\n')
    update(directory / 'xstring', string_header(text))
    entries = variables()
    ranges = [r for r in disc_ranges() if game.section_of(r.start).name == '.data']
    by_source = defaultdict(dict)
    for variable in entries:
        # A strong MASM definition overrides a tentative C definition.
        if not (variable.source.endswith('.c') and variable.assembly()):
            by_source[variable.source][variable.name] = variable
    sources = splits()
    gpu = {row.name: row.address for row in symbols()
           if 0x3d4910 <= row.address < 0x3d95e0 and row.name != 'transform_dirty'}
    seen = set()
    first = next(iter(sources))
    for source in sources:
        if source == UNITS:
            text = content(source).decode('latin-1')
            if text.count('_BSS    ') != 2:
                fail(f'{source}: expected one BSS segment')
            text = text.replace('_BSS    ', segment(0x4b4e50) + ' ')
            text = text.replace('.386', '.386\n        option dotname, casemap:none')
        elif handled(source) and source.endswith(('.c', '.cpp')):
            prefix = prelude(entries) if source == first else ''
            text = content(source).decode('latin-1')
            if source.startswith('sdk/d3d8/'):
                text = d3d.directives(source, text, gpu, seen)
            text = handler_order(source, text)
            text = directives(source, text, by_source[source], prefix)
            if source in readonly.SEPARATE:
                text, unit = readonly.separate(source, text)
                update(directory / 'source' / Path(source).with_suffix('.data.cpp'), unit)
        else:
            continue
        update(directory / 'source' / source, text)
    if gpu.keys() - seen:
        fail('missing Direct3D definitions: ' + ', '.join(sorted(gpu.keys() - seen)))
    update(directory / 'storage.inc', storage(entries, ranges) + unowned(game, ranges))


if __name__ == '__main__':
    main(Path(sys.argv[1]), Xbe(sys.argv[2]))
