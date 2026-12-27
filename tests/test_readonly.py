"""Constants, compiler-generated names and assembly data in the default build."""

import struct
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace

import coff
import readonly
import sdkorder
import segments
import things
from test_direct import fixture
from xbe import Section, Xbe


class ReadOnly(unittest.TestCase):
    def test_floating_point_order(self):
        self.assertEqual(len(list(readonly.real_layout())), 1400)
        game = Xbe.__new__(Xbe)
        game.data = struct.pack('<f4xdf12xf', 1., 1., 2., -2.)
        game.sections = [Section('.rdata', 0x400000, 64, 0, len(game.data), 0)]
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / 'order'
            path.write_text('0x00400000 4 8 4\n0x00400020 4\n')
            self.assertEqual(readonly.reals(game, path), {
                '__real@3f800000': 0x400000, '__real@3ff0000000000000': 0x400008,
                '__real@40000000': 0x400010, '__real@c0000000': 0x400020})
            for line in ('0x00400000 3', '123 4', '0x00400000 4 4 4', '0x00400024 4',
                         '0x00400000 8\n0x00400004 4'):
                path.write_text(line)
                with self.assertRaises(SystemExit):
                    readonly.reals(game, path)

    def test_string_probe_uses_pointer_offsets(self):
        names = ['??_C@_one', '??_C@_two']
        data = bytearray(struct.pack('<IIHIIH', 4, 3, 6, 0, 7, 6))
        table = SimpleNamespace(name='.data', size=8, count=2, relocations=0)
        symbols = [SimpleNamespace(index=i, name=n) for i, n in zip([3, 7], names)]
        probe = SimpleNamespace(path='p', sections={1: table}, symbols={2: symbols}, data=data)
        self.assertEqual(readonly.string_names(probe, [80, 90]), {names[0]: 90, names[1]: 80})
        for ref in [(0, 3, 6), (8, 3, 6), (2, 3, 6), (4, 7, 6), (4, 5, 6), (4, 3, 20)]:
            struct.pack_into('<IIH', data, 0, *ref)
            with self.assertRaisesRegex(SystemExit, 'invalid string reference'):
                readonly.string_names(probe, [80, 90])

    def test_only_the_two_root_paths_share_the_second_empty_string(self):
        for source, output in [('src/file/partition.cpp', 'path'), ('src/sound/stream.cpp', 'adx_root_path')]:
            call = f'root_path_join({output}, "");'
            suffix = rf'root_path_join({output}, "\0");'
            self.assertEqual(readonly.directives(source, call + ' other("");', {}), suffix + ' other("");')
            self.assertEqual(readonly.directives('other.cpp', call, {}), call)
            for changed in ['', call + call]:
                with self.assertRaisesRegex(SystemExit, 'one empty suffix'):
                    readonly.directives(source, changed, {})

    def test_early_literal_must_match_the_compiler_key(self):
        name = '__real@3f800000'
        order = readonly.Order.__new__(readonly.Order)
        order.early_keys, order.literals = {name: 0x3e94c0}, {}
        with TemporaryDirectory() as tmp, self.assertRaisesRegex(SystemExit, 'no compiler literal'):
            order.early(Path(tmp))
        for value in [1., 2.]:
            writer = coff.Writer()
            data = struct.pack('<f', value)
            writer.add('.rdata', coff.COMDAT, data, [(name, 0, False, True)])
            obj = coff.Object('a.obj', writer.write())
            if value == 1.:
                order.probe('a.cpp', obj)
                self.assertEqual(order.literals, {name: data})
            else:
                with self.assertRaisesRegex(SystemExit, 'invalid literal'):
                    order.probe('a.cpp', obj)

    def test_empty_literal_must_contain_one_terminator(self):
        order = readonly.Order.__new__(readonly.Order)
        order.early_keys, order.literals = {segments.EMPTY: 0x3e93e8}, {}
        for data in (b'x', b'\0\0'):
            writer = coff.Writer()
            writer.add('.rdata', coff.COMDAT, data, [(segments.EMPTY, 0, False, True)])
            with self.assertRaisesRegex(SystemExit, 'invalid literal'):
                order.probe('a.cpp', coff.Object('a.obj', writer.write()))

    def test_missing_scope_table_is_not_padding(self):
        order = readonly.Order.__new__(readonly.Order)
        with self.assertRaisesRegex(SystemExit, 'missing scope table'):
            order.native('sdk/xapi/thread.c', SimpleNamespace(sections={}))

    def test_adx_and_direct3d_keep_distinct_copies_of_the_same_float(self):
        key = '__real@46000000'
        name = sdkorder.renamed('sdk/adx/adx_header.c', key)
        self.assertEqual(name, key + '$ADX')
        self.assertEqual(sdkorder.renamed('sdk/d3d8/states.cpp', key), key)
        self.assertEqual(things.literal_size(name), 4)
        self.assertIsNone(things.literal_size(key + '$other'))

    def test_const_seg_covers_only_the_definition(self):
        entry = segments.Variable(0x3e94d0, 4, 'table', '_table', 'a.cpp')
        declaration = 'extern const int table[1];\n'
        body = 'extern const int table[1] = {\n    1,\n};'
        text = readonly.directives('a.cpp', declaration + body, {'table': entry})
        self.assertEqual(text, declaration + '#pragma const_seg(".ard$003e94d0")\n' + body +
                         '\n#pragma const_seg()')
        with self.assertRaisesRegex(SystemExit, 'one definition'):
            readonly.directives('a.cpp', declaration, {'table': entry})

    def test_a_definition_wraps(self):
        body = 'extern const unsigned int table[ROWS]\n                               [COLUMNS] = {\n#include "a/table.inc"\n};'
        entry = segments.Variable(0x3e94d0, 48, 'table', '_table', 'a.cpp')
        self.assertEqual(readonly.directives('a.cpp', 'extern int first;\n' + body, {'table': entry}),
                         'extern int first;\n#pragma const_seg(".ard$003e94d0")\n' + body + '\n#pragma const_seg()')

    def test_native_unit_keeps_only_the_header_and_definition(self):
        source = 'src/online/live.cpp'
        header = '#include "online/live.h"\n#define ONLINE_TASKS 2\n'
        declaration = 'extern XONLINETASK_HANDLE *const online_task_handles[ONLINE_TASKS]'
        body = declaration + ' = {\n    &stats_task, &logon_task};'
        entry = segments.Variable(0x414454, 8, 'online_task_handles', '_handles', source)
        text = header + 'int first;\n' + body + '\nint last;\n'
        result = readonly.directives(source, text, {entry.name: entry})
        owner, native = readonly.separate(source, result)
        self.assertEqual(owner, text.replace(body, declaration + ';'))
        self.assertEqual(native, header + '__declspec(selectany) ' + body + '\n')
        with self.assertRaisesRegex(SystemExit, 'expected header'):
            readonly.separate(source, result[len(header):])

    def test_constant_sections_keep_their_storage_class(self):
        v = segments.Variable(0x3ec410, 8, 'pattern', '_pattern', 'a.cpp')
        lines = segments.prelude([v]).splitlines()
        self.assertEqual(lines[0], '#pragma const_seg(".ard$003ec410")')
        self.assertEqual(lines[-1], '#pragma const_seg()')
        self.assertEqual(len(lines), 65)
        self.assertTrue(all('const_seg' in line for line in lines))

    def test_reorder_assembly_strings_preserves_labels(self):
        data = bytearray(fixture(0x40300040))
        struct.pack_into('<H', data, 52, 0)
        data[60:72] = b'first\0\0\0end\0'
        obj = coff.Object('a', data)
        targets = {n: SimpleNamespace(name=n, address=a, length=z) for n, a, z in
                   [('_last', 0x1000, 3), ('_first', 0x1004, 5)]}
        self.assertEqual(readonly.dial(obj, 1, targets), ('__last', 0x1000))
        result = coff.Object('b', obj.data)
        section = result.sections[1]
        self.assertTrue(section.flags & coff.COMDAT)
        self.assertEqual(result.data[section.offset:section.offset + section.size], b'end\0first\0\0\0')
        self.assertEqual([(s.name, s.value) for s in result.symbols[1][1:]], [('__last', 0), ('_first', 4)])
