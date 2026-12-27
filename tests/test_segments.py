"""Pre-link placement of globals in the default build."""

import re
import struct
import unittest

import d3d
import readonly
import segments
from config import DiscRange, Symbol, content, splits, symbols
from xbe import Section, Xbe


class Unowned(unittest.TestCase):
    def game(self, first=0x4222ac, empty=0x3e93e8):
        game = Xbe.__new__(Xbe)
        game.sections = [Section('.rdata', 0x3e93e8, 4, 0, 4, 0), Section('.data', 0x4222a8, 0x38e8, 4, 0x38e8, 0)]
        game.data = bytes(4) + struct.pack('<II', 255, first) + bytes(0x38e8 - 12) + struct.pack('<I', empty)
        return game

    def test_words_come_from_the_game_and_pointers_stay_symbolic(self):
        ranges = [DiscRange(0x4222a8, 0x4222b0, (0x4222ac,)), DiscRange(0x425b8c, 0x425b90, (0x425b8c,))]
        text = segments.unowned(self.game(), ranges)
        self.assertIn('dd 0000000ffh', text)
        self.assertIn('dd offset unowned_004222a8 + 4', text)
        self.assertIn(f'dd offset {segments.EMPTY}', text)
        self.assertNotIn('003e93e8', text)

    def test_no_other_zero_byte_stands_in_for_the_empty_string(self):
        with self.assertRaisesRegex(SystemExit, 'no name here') as refused:
            segments.unowned(self.game(empty=0x3e93e9), [DiscRange(0x425b8c, 0x425b90, (0x425b8c,))])
        self.assertNotIn('3e93e9', str(refused.exception))
        with self.assertRaisesRegex(SystemExit, 'no name here'):
            segments.unowned(self.game(first=0x3e93e8), [DiscRange(0x4222a8, 0x4222b0, (0x4222ac,))])


class Definitions(unittest.TestCase):
    def test_every_source_defines_a_placed_variable_once(self):
        # The scan reads the text before the preprocessor does, so two
        # definitions under one #ifdef stop the direct build.
        spans = (segments.INITIAL, segments.EARLY, segments.LATE, (readonly.TABLES, readonly.POOL))
        placed = {r.name: r.address for r in symbols()
                  if r.name in readonly.POOLED or any(a <= r.address < b for a, b in spans)}
        gpu = {r.name: r.address for r in symbols()
               if 0x3d4910 <= r.address < 0x3d95e0 and r.name != 'transform_dirty'}
        constant = re.compile(r'^(?:extern |const )[^;=]*?\b(\w+)(?:\[[^\]]*\])* =', re.MULTILINE)
        seen = set()
        for source in splits():
            if source == segments.UNITS or not segments.handled(source) or not source.endswith(('.c', '.cpp')):
                continue
            with self.subTest(source):
                text = content(source).decode('latin-1')
                names = [m[1] for line in text.splitlines() if (m := segments.DEFINITION.match(line))]
                names += constant.findall(text)
                table = {n: segments.Variable(placed[n], 4, n, n, source) for n in names if n in placed}
                if source.startswith('sdk/d3d8/'):
                    text = d3d.directives(source, text, gpu, seen)
                segments.directives(source, segments.handler_order(source, text), table)


class ZeroStorage(unittest.TestCase):
    def variable(self, address, size=4, name='v'):
        return segments.Variable(address, size, name, '_' + name, 'a.cpp')

    def test_declare_segments_in_full_groups_before_definitions(self):
        entries = [self.variable(0x480000 + 4 * i) for i in range(65)]
        for count, expected in ((1, 64), (64, 64), (65, 128)):
            lines = segments.prelude(entries[:count]).splitlines()
            self.assertEqual(len(lines), expected + 1)
            self.assertEqual(len(set(lines)), len(lines))
            self.assertEqual(lines[0], '#pragma bss_seg(".zbss$00480000")')
            self.assertEqual(lines[-1], '#pragma bss_seg()')

    def test_initialized_names_come_first_and_use_data_seg(self):
        data = self.variable(0x41ce00)
        zero = self.variable(0x479f60)
        prelude = segments.prelude([zero, data]).splitlines()
        self.assertEqual(prelude[0], '#pragma data_seg(".ad$0041ce00")')
        self.assertEqual(prelude[64], '#pragma data_seg()')
        self.assertEqual(prelude[65], '#pragma bss_seg(".zbss$00479f60")')
        self.assertEqual(len(prelude), 130)
        self.assertEqual(segments.segment(0x4529f0), '.data$004529f0')

    def test_word_alignment_also_applies_before_the_extern_declaration(self):
        table = {'piece_tint': self.variable(0x4422a4, 76, 'piece_tint')}
        source = '#include "tint.h"\nPieceTint piece_tint = {0};\n'
        result = segments.directives('a.cpp', source, table)
        self.assertLess(result.index('extern __declspec(align(4))'), result.index('#include'))
        self.assertIn('__declspec(align(4)) PieceTint piece_tint = {0};', result)

    def test_declaration_and_reference_are_left_alone(self):
        source = 'extern int v;\nint v;\nvoid f() { v++; }\n'
        result = segments.directives('a.cpp', source, {'v': self.variable(0xd215c0)})
        self.assertEqual(result, '#line 1 "a.cpp"\nextern int v;\n#pragma data_seg(".bss$00d215c0")\n'
                         '#pragma bss_seg(".bss$00d215c0")\n#line 2 "a.cpp"\nint v;\n'
                         '#pragma data_seg()\n#pragma bss_seg()\n#line 3 "a.cpp"\nvoid f() { v++; }\n')

    def test_a_pointer_to_a_function_is_a_definition(self):
        source = 'int (*v)(int) = 0;\n'
        result = segments.directives('a.cpp', source, {'v': self.variable(0x479f60)})
        self.assertIn('#line 1 "a.cpp"\n' + source + '#pragma data_seg()\n', result)

    def test_include_replaces_only_the_four_unused_pointers(self):
        first = 'void *focus_states_set_taker = (void *)focus_states_set;\n'
        other = 'void *other_taker = (void *)other;\n'
        actual = segments.directives('a.cpp', first + other, {})
        self.assertEqual(actual, '#line 1 "a.cpp"\nextern void *focus_states_set_taker;\n' + other)
        with self.assertRaisesRegex(SystemExit, 'unexpected initializer'):
            segments.directives('a.cpp', first.replace('(void *)focus_states_set;', '0;'), {})

    def test_keep_multiline_initializer_together(self):
        source = 'int v[2] = {\n    first(), second(),\n};\n'
        result = segments.directives('a.cpp', source, {'v': self.variable(0x479f60, 8)})
        self.assertIn(source + '#pragma data_seg()\n#pragma bss_seg()\n#line 4', result)

    def test_short_at_half_word_boundary_uses_assembly(self):
        v = self.variable(0x479f62, 2)
        text = segments.directives('a.cpp', 'unsigned short v;\n', {'v': v})
        self.assertIn('extern unsigned short v;', text)
        for source in ('unsigned short v = 1;\n', 'unsigned short v = {\n1};\n'):
            with self.assertRaisesRegex(SystemExit, 'expected zero storage'):
                segments.directives('a.cpp', source, {'v': v})

    def test_c_short_alignment_precedes_the_header(self):
        source = '#include "scene.h"\nunsigned short scene_current;\n'
        short = segments.Variable(0xdb9c6e, 2, 'scene_current', '_scene_current', 'src/scene/scene.c')
        text = segments.directives(short.source, source, {short.name: short})
        aligned = '__declspec(align(2)) unsigned short scene_current;'
        self.assertTrue(text.startswith('extern ' + aligned + '\n'))
        self.assertIn('#pragma bss_seg(".bss$00db9c6e")', text)
        self.assertIn('\n' + aligned + '\n', text)
        self.assertNotIn('#pragma data_seg("', text)

    def test_small_c_storage_depends_on_the_definition(self):
        matrix = segments.Variable(0xd52688, 4, 'matrix_top', '_matrix_top', 'src/math/matrix_stack.c')
        self.assertFalse(matrix.assembly())
        self.assertTrue(matrix._replace(source='sdk/xapi/heap.c').assembly())
        self.assertTrue(matrix._replace(size=64).assembly())

    def test_shared_subsection_counts_the_alignment_gap_once(self):
        first = self.variable(0xdb9ac0, 1, 'online_level')
        second = segments.Variable(0xdb9ac2, 2, 'map_current', '_map_current', 'src/map/map.c')
        label = segments.segment(first.address)
        self.assertEqual(label, segments.segment(second.address))
        self.assertEqual(segments.prelude([first, second]).count(label), 1)
        variables = [self.variable(segments.EARLY[0]), self.variable(segments.LATE[0]),
                     first, second, self.variable(0xdb9ac4)]
        self.assertNotIn(label + 'z', segments.storage(variables))
        with self.assertRaisesRegex(SystemExit, 'overlapping storage'):
            segments.storage(variables + [self.variable(0xdb9ac1, 1)])

    def test_alias_for_a_word_load_never_changes_stores_or_allocates_storage(self):
        name = 'scene_wait_operand'
        source = 'number = scene_wait_operand;\nscene_wait_operand = 0;\n'
        source += 'stage_files_found(scene_wait_operand);\nkind = scene_wait_kind;\n'
        path = 'src/scene/scene.cpp'
        result = segments.directives(path, source, {})
        self.assertIn('number = scene_wait_operand_word;', result)
        self.assertIn('scene_wait_operand = 0;', result)
        self.assertNotIn('scene_wait_operand_word = 0;', result)
        with self.assertRaisesRegex(SystemExit, 'expected one use'):
            segments.directives(path, source + source, {})
        row = Symbol(0x8d3a5a, name, path)
        self.assertEqual(list(segments.with_aliases([row])), [row, row._replace(name=name + '_word')])
        asm = segments.storage([self.variable(segments.EARLY[0]), self.variable(segments.LATE[0]),
                                self.variable(row.address, 2, name)])
        self.assertIn('_scene_wait_operand_word label word', asm)
        self.assertNotIn('_scene_wait_operand_word db', asm)

    def test_require_one_definition(self):
        for text in ('int v;\nint v;\n', 'extern int v;\n', 'int v[2] = {\n'):
            with self.assertRaises(SystemExit):
                segments.directives('a.cpp', text, {'v': self.variable(0x479f60)})

    def test_descriptor_padding_follows_the_compiler_sizes(self):
        entries = [self.variable(segments.INITIAL[0]), self.variable(0x452934, 64),
                   self.variable(0x4529f0), self.variable(0x45aab0),
                   self.variable(segments.EARLY[0]), self.variable(segments.LATE[0])]
        text = segments.storage(entries)
        self.assertIn(".ad$00452934z segment byte public 'DATA'\n    db 124 dup(0)", text)
        for start, extra in ((0x45aa70, 2), (0x45aa90, 1), (0x45b704, 1)):
            label = segments.segment(start)
            self.assertIn(f"{label}z segment byte public 'DATA'\n    db {extra} dup(0)", text)
        with self.assertRaisesRegex(SystemExit, 'invalid allocation'):
            segments.storage(entries + [self.variable(0x45aa58)])

    def test_gaps_follow_the_previous_variable_and_cannot_overlap(self):
        variables = [self.variable(0x479f60, 2), self.variable(0x479f62, 2, 'x'),
                     self.variable(0x479f68), self.variable(segments.LATE[0])]
        asm = segments.storage(variables)
        self.assertIn('public _x\n_x db 2 dup(?)', asm)
        self.assertIn(".zbss$00479f62z segment byte public 'BSS'\n    db 4 dup(?)", asm)
        self.assertNotIn('db 0 dup', asm)
        with self.assertRaisesRegex(SystemExit, 'overlapping storage'):
            segments.storage(variables + [self.variable(0x479f69)])
