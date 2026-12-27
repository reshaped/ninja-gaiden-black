"""Object preparation and the independent checks of the default build."""

import struct
import unittest
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import DEFAULT, Mock, patch

import coff
import d3d
import direct
import sdkorder
import segments
from config import DiscRange, Symbol
from image import Placed
from xbe import Section, Xbe


def fixture(flags=coff.CODE):
    """A section with two public symbols and references to both."""
    entries = [coff.SYMBOL.pack(b'GROUP', 0, 1, 0, coff.STATIC, 1),
               struct.pack('<IH12x', 12, 2),
               coff.SYMBOL.pack(b'_last', 8, 1, 0, coff.EXTERNAL, 0),
               coff.SYMBOL.pack(b'_first', 0, 1, 0, coff.EXTERNAL, 0)]
    body = struct.pack('<III', 1, 0, 2)
    relocs = struct.pack('<IIHIIH', 0, 2, 6, 8, 3, 6)
    header = struct.pack('<HHIIIHH', 0x14c, 1, 0, 60 + len(body + relocs), len(entries), 0, 0)
    group = struct.pack('<8s8xIII4xH2xI', b'GROUP', len(body), 60, 60 + len(body), 2, flags)
    return header + group + body + relocs + b''.join(entries) + struct.pack('<I', 4)


class Coff(unittest.TestCase):
    def test_bad_headers(self):
        for data in (b'', b'\0\0' + fixture()[2:], fixture()[:-8]):
            with self.assertRaises(SystemExit):
                coff.Object('broken', data)

    def test_crt_type_descriptors_keep_their_vtable_relocations(self):
        writer = coff.Writer()
        for name, (_, size) in sdkorder.DESCRIPTORS.items():
            writer.add('.data', 0xc0300040 | coff.COMDAT, bytes(size), [(name, 0, False, True)],
                       [(0, '??_7type_info@@6B@', coff.DIR32)])
        obj = coff.Object('a', writer.write())
        updated = sdkorder.runtime('sdk/libcpmt/string.cpp', obj, {})
        result = coff.Object('b', updated)
        vtable, = result.symbols[0]
        self.assertEqual(vtable.name, '??_7type_info@@6B@')
        for number, (address, size) in enumerate(sdkorder.DESCRIPTORS.values(), 1):
            section = result.sections[number]
            self.assertEqual(section.name, f'.data${address:08x}')
            self.assertEqual(section.size, size)
            selection = result.data[result.at(result.definition(number) + 1) + 14]
            self.assertEqual(selection, coff.IMAGE_COMDAT_SELECT_LARGEST)
            relocation = struct.unpack_from('<IIH', result.data, section.relocations)
            self.assertEqual(relocation, (0, vtable.index, coff.DIR32))

    def test_whole_subsection_keeps_labels_and_relocations(self):
        obj = coff.Object('a', fixture(0xc0300040))
        label = '.ad$0041baf0'
        obj.subsection(1, label)
        result = coff.Object('b', obj.data)
        self.assertEqual(result.sections[1].name, label)
        self.assertEqual(result.symbols[1][0].name, label)
        self.assertEqual(result.symbols[1][1:], obj.symbols[1][1:])
        self.assertEqual(result.sections[1].flags, 0xc0100040)
        self.assertEqual(result.data[60:obj.table], fixture(0xc0300040)[60:obj.table])
        with self.assertRaises(SystemExit):
            obj.subsection(1, 'short')

    def test_package_moves_the_key_and_keeps_both_references(self):
        obj = coff.Object('a', fixture())
        obj.package(1, obj.symbols[1][2])
        obj.align(obj.sections[1], 16)
        result = coff.Object('b', obj.data)
        section = result.sections[1]
        self.assertTrue(section.flags & coff.COMDAT)
        self.assertEqual(section.flags & coff.ALIGNMENT, 5 << 20)
        self.assertEqual([s.name for s in result.symbols[1]], ['GROUP', '_first', '_last'])
        self.assertEqual(struct.unpack_from('<IIHIIH', result.data, section.relocations), (0, 3, 6, 8, 2, 6))
        self.assertEqual(result.data[result.at(1) + 14], 1)
        with self.assertRaises(SystemExit):
            result.package(1, result.symbols[1][1])

    def test_relocation_padding_has_no_references_to_the_game(self):
        directory = Path(self.enterContext(TemporaryDirectory()))
        path = direct.relocation_padding(directory)
        obj = coff.Object(path, path.read_bytes())
        section, = obj.sections.values()
        self.assertTrue(section.flags & coff.COMDAT)
        self.assertEqual(section.count * 2, 25_556)
        self.assertEqual(section.size, 4 * section.count)
        _, key = obj.symbols[1]
        for i in range(section.count):
            field = struct.unpack_from('<IIH', obj.data, section.relocations + 10 * i)
            self.assertEqual(field, (4 * i, key.index, coff.DIR32))

    def test_direct3d_constants_share_their_keys_with_ltcg(self):
        directory = Path(self.enterContext(TemporaryDirectory()))
        path = directory / 'sections.obj'
        flags = 0xc0100040
        writer = coff.Writer()
        writer.add('D3D_A$003d49ac', flags | coff.COMDAT, struct.pack('<f', 0.53125),
                   [('__real@3f080000', 0, False, True)])
        writer.add('D3D_A$003d4ad0', flags | coff.COMDAT, struct.pack('<f', 8192.0),
                   [('__real@46000000', 0, False, True)])
        # Keep the section symbols, but start with ordinary sections as MASM emits them.
        obj = coff.Object(path, writer.write())
        for number, section in obj.sections.items():
            struct.pack_into('<I', obj.data, section.header + 36, flags)
            obj.data[obj.at(obj.definition(number) + 1) + 14] = 0
        path.write_bytes(obj.data)
        with self.assertRaisesRegex(SystemExit, 'expected COMDAT'):
            obj.select(1, coff.IMAGE_COMDAT_SELECT_LARGEST)
        linked = direct.sections_object(directory)
        result = coff.Object(linked, linked.read_bytes())
        for number, value in [(1, 0.53125), (2, 8192.0)]:
            section = result.sections[number]
            label, key = result.symbols[number]
            self.assertEqual(section.flags, flags | coff.COMDAT)
            self.assertEqual(result.data[result.at(label.index + 1) + 14], coff.IMAGE_COMDAT_SELECT_LARGEST)
            self.assertEqual(key.index, label.index + 2)
            self.assertEqual(result.data[section.offset:section.offset + section.size], struct.pack('<f', value))
        obj.data[obj.sections[2].offset] ^= 1
        path.write_bytes(obj.data)
        with self.assertRaisesRegex(SystemExit, 'unexpected constant'):
            direct.sections_object(directory)
        path.write_bytes(fixture(flags))
        with self.assertRaisesRegex(SystemExit, 'missing Direct3D section'):
            direct.sections_object(directory)

    def test_writer_requires_one_public_comdat_key_at_zero(self):
        key = ('_jump', 0, True, True)
        for labels in ([], [key, ('_alias', 0, True, True)],
                       [('_jump', 0, True, False)], [('_jump', 1, True, True)]):
            with self.subTest(labels=labels), self.assertRaisesRegex(SystemExit, 'COMDAT key'):
                coff.Writer().add('.text', coff.CODE | coff.COMDAT, bytes(6), labels)

    def test_padding_preserves_the_body_and_relocation_table(self):
        data = fixture()
        obj = coff.Object('a', data)
        obj.pad_code(1, 3)
        result = coff.Object('b', obj.data)
        section = result.sections[1]
        self.assertEqual(section.size, 15)
        self.assertEqual(result.data[section.offset:section.offset + 15], data[60:72] + b'\xcc' * 3)
        self.assertEqual(result.data[section.relocations:section.relocations + 20], data[72:92])
        self.assertEqual(struct.unpack_from('<I', result.data, result.at(1))[0], 15)

    def test_subsections_retain_their_symbols_and_rebase_their_relocations(self):
        obj = coff.Object('a', fixture(0x40300040))
        _, last, first = obj.symbols[1]
        obj.rename(first, '_a_long_public_name')
        parts = {1: [(first, 4, 'GROUP$2000', 8, 0x40100040),
                     (last, 4, 'GROUP$1000', 4, 0x40100040)]}
        result = coff.Object('b', obj.divide(parts))
        for n, (name, label, index, value, target) in enumerate([
                ('GROUP$2000', '_a_long_public_name', 3, 1, 2), ('GROUP$1000', '_last', 2, 2, 3)], 1):
            section = result.sections[n]
            self.assertEqual(section.name, name)
            self.assertIn((label, index, 0), [(s.name, s.index, s.value) for s in result.symbols[n]])
            self.assertEqual(struct.unpack_from('<I', result.data, section.offset)[0], value)
            self.assertEqual(struct.unpack_from('<IIH', result.data, section.relocations), (0, target, 6))
        self.assertEqual(result.sections[1].size, 8)
        with self.assertRaises(SystemExit):
            obj.divide({1: parts[1][:1]})

    def test_a_reference_to_the_section_symbol_cannot_be_divided(self):
        # GROUP+8 is the first byte of _last, which leaves for another subsection.
        data = bytearray(fixture(0x40300040))
        struct.pack_into('<I', data, 68, 8)
        struct.pack_into('<IIH', data, 82, 8, 0, 6)
        obj = coff.Object('a', data)
        _, last, first = obj.symbols[1]
        with self.assertRaisesRegex(SystemExit, 'section symbol of GROUP'):
            obj.divide({1: [(first, 8, 'GROUP$2000', 8, 0x40100040), (last, 4, 'GROUP$1000', 4, 0x40100040)]})

    def test_uninitialized_sections_do_not_store_fill_bytes(self):
        data = bytearray(fixture(0xc0300080))
        struct.pack_into('<II', data, 40, 0, 0)
        struct.pack_into('<H', data, 52, 0)
        obj = coff.Object('a', data)
        _, last, first = obj.symbols[1]
        parts = {1: [(first, 4, 'B$1', 64, 0xc0100080), (last, 4, 'B$2', 4, 0xc0100080)]}
        result = coff.Object('b', obj.divide(parts))
        self.assertEqual([(s.size, s.offset) for s in result.sections.values()], [(64, 0), (4, 0)])
        with self.assertRaisesRegex(SystemExit, 'initialized input'):
            coff.Object('c', fixture(0x40300040)).divide(parts)

    def test_cannot_hide_an_unaccounted_relocation_in_zero_padding(self):
        data = bytearray(fixture(0x40300040))
        struct.pack_into('<I', data, 72, 4)
        obj = coff.Object('a', data)
        _, last, first = obj.symbols[1]
        with self.assertRaisesRegex(SystemExit, 'relocation'):
            obj.divide({1: [(first, 4, 'G$1', 4, 0), (last, 4, 'G$2', 4, 0)]})


class Supplemental(unittest.TestCase):
    def test_readonly_data_uses_relocations_for_local_and_external_pointers(self):
        directory = Path(self.enterContext(TemporaryDirectory()))
        start = 0x3e3308
        game = Xbe.__new__(Xbe)
        game.sections = [Section('.rdata', start, 12, 0, 12, 0)]
        game.data = struct.pack('<III', start + 8, 0x3e16a8, 17)
        constants = SimpleNamespace(names={'_path': 0x3e16a8}, sizes={})
        ranges = [DiscRange(start, start + 12, (start, start + 4))]
        with patch.object(direct, 'disc_ranges', return_value=ranges), patch.dict('os.environ', WINE='wine'):
            path = direct.supplemental(directory, constants, game)
            obj = coff.Object(path, path.read_bytes())
            section = obj.sections[1]
            self.assertEqual(section.count, 2)
            self.assertEqual(struct.unpack_from('<III', obj.data, section.offset), (8, 0, 17))
            self.assertEqual([s.name for s in obj.symbols[0]], ['_path'])
            self.assertEqual(constants.sizes, {start: 12})
            with self.assertRaisesRegex(SystemExit, 'invalid read-only input'):
                direct.supplemental(directory, constants, game)
            constants.sizes.clear()
            constants.names.clear()
            with self.assertRaisesRegex(SystemExit, 'no linker name') as refused:
                direct.supplemental(directory, constants, game)
            self.assertNotIn('3e16a8', str(refused.exception))


class Kernel(unittest.TestCase):
    def setUp(self):
        self.directory = Path(self.enterContext(TemporaryDirectory()))
        self.path = self.directory / 'kernel.def'
        self.path.write_text('EXPORTS\nDbgBreakPoint@0 @5 NONAME\nExEventObjectType @16 NONAME DATA\n'
                             '@KfLowerIrql@4 @161 NONAME\nRtlUnwind@16 @312 NONAME\n')
        self.table = {'DbgBreakPoint': 0x32f8c2, 'RtlUnwind': 0x377230}
        self.game = Xbe.__new__(Xbe)
        self.game.data = struct.pack('<5I', 0x800000a1, 0x80000138, 0x80000010, 0x80000005, 0)
        size = len(self.game.data)
        section = Section('.rdata', 0x2000, size, 0, size, 0)
        self.game.sections = [section]
        self.enterContext(patch.object(direct.readonly, 'START', section.start + size))

    def test_jumps_use_the_original_import_slots(self):
        path = direct.kernel(self.directory, direct.linkdata.kernel_exports(self.path), self.table, self.game)
        obj = coff.Object(path, path.read_bytes())
        iat = next(i for i, s in obj.sections.items() if s.name == '.idata$5')
        section = obj.sections[iat]
        self.assertEqual(obj.data[section.offset:section.offset + section.size], self.game.data)
        slots = {s.name: s for s in obj.symbols[iat]}
        self.assertEqual({name: s.value for name, s in slots.items()},
                         {'__imp_@KfLowerIrql@4': 0, '__imp__RtlUnwind@16': 4,
                          '__imp__ExEventObjectType': 8, '__imp__DbgBreakPoint@0': 12})

        jumps = []
        for i, section in obj.sections.items():
            if not section.flags & coff.CODE:
                continue
            self.assertTrue(section.flags & coff.COMDAT)
            self.assertEqual(obj.data[section.offset:section.offset + section.size], b'\xff\x25' + bytes(4))
            label, key = obj.symbols[i]
            self.assertEqual((label.name, label.storage, label.auxiliary), ('.text', coff.STATIC, 1))
            self.assertEqual(struct.unpack_from('<IH8xB', obj.data, obj.at(label.index + 1)),
                             (6, 1, coff.IMAGE_COMDAT_SELECT_NODUPLICATES))
            self.assertEqual((key.index, key.value, key.kind, key.storage),
                             (label.index + 2, 0, coff.FUNCTION, coff.EXTERNAL))
            self.assertEqual(section.count, 1)
            self.assertEqual(struct.unpack_from('<IIH', obj.data, section.relocations),
                             (2, slots['__imp_' + key.name].index, coff.DIR32))
            jumps.append(key.name)
        self.assertCountEqual(jumps, ['_DbgBreakPoint@0', '_RtlUnwind@16'])

    def test_invalid_ordinals_duplicates_and_missing_terminator(self):
        original = self.game.data
        for slot, value in [(0, 161), (0, 0x800000ff), (1, 0x800000a1), (4, 1)]:
            with self.subTest(slot=slot, value=value), self.assertRaisesRegex(SystemExit, 'kernel import slots'):
                self.game.data = bytearray(original)
                struct.pack_into('<I', self.game.data, slot * 4, value)
                direct.kernel(self.directory, direct.linkdata.kernel_exports(self.path), self.table, self.game)

    def test_imports_require_one_readonly_section(self):
        section, = self.game.sections
        for count in (0, 2):
            self.game.sections = [section] * count
            with self.subTest(count=count), self.assertRaisesRegex(SystemExit, r'expected one \.rdata section'):
                direct.kernel(self.directory, direct.linkdata.kernel_exports(self.path), self.table, self.game)

    def test_imports_must_end_at_the_first_readonly_definition(self):
        section, = self.game.sections
        for change in (dict(start=section.start - 4), dict(size=section.size - 4, stored=section.stored - 4)):
            self.game.sections = [section._replace(**change)]
            with self.subTest(change=change), self.assertRaisesRegex(SystemExit, 'kernel import table size'):
                direct.kernel(self.directory, direct.linkdata.kernel_exports(self.path), self.table, self.game)


class HandlerOrder(unittest.TestCase):
    def test_only_the_copy_constructor_uses_the_assign_alias(self):
        source = ('basic_string(const _Myt& _Right)\n'
                  '{ assign(_Right, 0, npos); }\n'
                  'void other() { assign(_Right, 1, npos); }\n')
        modified = segments.string_header(source)
        self.assertIn('{ _Assign_copy(_Right, 0, npos); }', modified)
        self.assertIn('void other() { assign(_Right, 1, npos); }', modified)
        self.assertIn(f'/alternatename:{segments.ASSIGN_COPY}={segments.ASSIGN}', modified)
        # The same call in another method is not the copy constructor's.
        elsewhere = ('basic_string(const _Myt& _Right)\n{ _Tidy(); }\n'
                     'void other() { assign(_Right, 0, npos); }\n')
        nested = source.replace('{ assign', '{ if (this) { } assign')
        for unexpected in (source + source, source.replace('npos', '0'), elsewhere, nested):
            with self.subTest(source=unexpected), self.assertRaisesRegex(SystemExit, 'xstring:'):
                segments.string_header(unexpected)
        both = segments.string_header(source.replace('1, npos', '0, npos'))
        self.assertIn('void other() { assign(_Right, 0, npos); }', both)

    def test_both_list_instantiations_get_the_same_discarded_dependency(self):
        source = '#include <list>\nvoid after();\n'
        for path in ('src/ui/draw_list.cpp', 'src/render/vertex_buffer_pool.cpp'):
            modified = segments.handler_order(path, source)
            self.assertLess(modified.index('::score_panel_flush();'), modified.index('#include <stdexcept>'))
            self.assertLess(modified.index('pop_macro("_TRY_BEGIN")'), modified.index('#include <list>'))
            self.assertLess(modified.index('::unlocks_from_other_title();'), modified.index('#include <list>'))
            self.assertTrue(modified.endswith('#include <list>\n#pragma pop_macro("_THROW")\nvoid after();\n'))
            with self.assertRaisesRegex(SystemExit, 'one list include'):
                segments.handler_order(path, source + source)
        self.assertEqual(segments.handler_order('other.cpp', source), source)

    def test_empty_callbacks_have_public_order_keys_only_in_their_own_files(self):
        private = 'static void other(void) {}\n'
        for path, name in segments.CALLBACKS.items():
            definition = f'void {name}(void) {{}}\n'
            source = private + 'static ' + definition
            self.assertEqual(segments.handler_order(path, source), private + definition)
            self.assertEqual(segments.handler_order('other.cpp', source), source)
            with self.assertRaisesRegex(SystemExit, 'one static definition'):
                segments.handler_order(path, private)

    def test_changed_handler_fails_the_code_check(self):
        sections = [SimpleNamespace(name=f'code{i}', flags=coff.CODE, start=0x379f40 + i, size=1) for i in range(9)]
        image = SimpleNamespace(sections=sections, fields_in=lambda a, b: ())
        game = SimpleNamespace(sections=sections, read=lambda a, n: bytes(n))
        built = SimpleNamespace(read=lambda a, n: b'\x01' if a == 0x379f48 else bytes(n))
        with patch('builtins.print'), self.assertRaisesRegex(SystemExit, '0x00379f48'):
            direct.check_code(image, 0, game, built)


class Direct(unittest.TestCase):
    def test_wine_checks_the_directory_and_every_relocated_reference(self):
        game, built = Xbe.__new__(Xbe), Xbe.__new__(Xbe)
        game.base = built.base = 0
        game.sections = built.sections = [Section('.text', 0x379b00, 0x400, 0x200, 0x400, 0),
                                          Section('.rdata', 0x3e1600, 0x34b00, 0x600, 0x34b00, 0)]
        game.data, built.data = bytearray(0x35100), bytearray(0x35100)
        image = SimpleNamespace(header=0, data=bytes(12), base=0, fields={},
                                directories=[(0, 0)] * 6 + [(0x415ea0, 28)])

        def put(xbe, address, data):
            section = xbe.section_of(address)
            at = section.offset + address - section.start
            xbe.data[at:at + len(data)] = data

        for field, target in ((0x379bfc, 0x415ea0), (0x379e78, 0x415eac), (0x379e63, 0x415eb8)):
            image.fields[field] = True
            put(game, field, struct.pack('<I', target))
            put(built, field, struct.pack('<I', 0x3e1670 + target - 0x415ea0))
        put(game, 0x415ea0, bytes(range(28)))
        put(built, 0x3e1670, bytes(range(28)))
        put(built, 0x415ea0, struct.pack('<7I', 0, 0, 0, 2, 64, 0x41607c, 0x41607c))
        put(built, 0x416080, bytes(range(20)))
        with patch('imagebld.prepare', return_value=()), patch('executable.write', return_value=built.data):
            direct.check_wine(image, 0, game, built)
            for at in (0x379bfc, 0x379e78, 0x379e63, 0x3e1671, 0x415e9f, 0x415eb4, 0x415ebc, 0x416094):
                before = built.read(at, 1)
                put(built, at, b'\xff')
                with self.subTest(at=at), self.assertRaises(SystemExit):
                    direct.check_wine(image, 0, game, built)
                put(built, at, before)

    def test_check_each_folded_alias_after_the_same_rebase(self):
        table = [Symbol(0x11000, name, '') for name in ('f', 'g')]
        image = SimpleNamespace(symbols=[Placed(0x401000, '_f@4', True), Placed(0x401000, '?g@@YAXXZ', True)],
                                in_code=lambda address: True)
        self.assertEqual(direct.addresses(image, -0x3f0000, table), {0x11000: ['f', 'g']})
        image.symbols[1] = Placed(0x401004, '?g@@YAXXZ', True)
        with self.assertRaisesRegex(SystemExit, 'g at 0x00011004'):
            direct.addresses(image, -0x3f0000, table)

        image.symbols.pop()
        with self.assertRaisesRegex(SystemExit, 'g: missing function'):
            direct.check_functions(image, -0x3f0000, table)

    def test_loaded_size_and_permissions_are_required_even_for_all_zero_data(self):
        game = Xbe.__new__(Xbe)
        game.data = bytes(4)
        game.sections = [Section('D', 0x1000, 16, 0, 4, 1)]
        built = Xbe.__new__(Xbe)
        built.data = b'abc'
        built.sections = [Section('D', 0x1000, 16, 0, 3, 1)]
        self.assertEqual(direct.sections(game, built), {'D': 3})
        for field in ('start', 'size', 'flags'):
            built.sections = [game.sections[0]._replace(**{field: 2})]
            with self.assertRaisesRegex(SystemExit, field):
                direct.sections(game, built)

    def test_code_report_excludes_only_four_bytes_per_absolute_relocation(self):
        game = Xbe.__new__(Xbe)
        game.data = b'abcdef'
        game.sections = [Section('.text', 0x11000, 6, 0, 6, 0)]
        built = Xbe.__new__(Xbe)
        built.data = b'ABCDEF'
        built.sections = game.sections
        image = SimpleNamespace(fields_in=lambda start, end: [0x401001], fields={0x401001: True})
        args = image, -0x3f0000, game, built, game.sections[0]
        self.assertEqual(direct.nonabsolute_differences(*args), [(0x11000, 0), (0x11005, 0)])
        image.fields[0x401001] = False
        self.assertEqual(direct.nonabsolute_differences(*args), [(0x11000, 0), (0x11001, 1), (0x11002, 1),
                                                          (0x11003, 1), (0x11004, 1), (0x11005, 0)])
        image.fields_in = lambda start, end: [end - 3]
        with self.assertRaisesRegex(SystemExit, 'crosses section end'):
            direct.nonabsolute_differences(*args)

    def test_data_check_rejects_changes_in_old_type_info_gap(self):
        game = Xbe.__new__(Xbe)
        game.sections = [Section('.data', 0x4529ef, 2, 0, 2, 0)]
        game.data = b'ab'
        built = Xbe.__new__(Xbe)
        built.sections = game.sections
        built.data = b'AB'
        image = SimpleNamespace(fields_in=lambda start, end: [])
        with self.assertRaisesRegex(SystemExit, 'unexpected difference .*0x004529ef'):
            direct.check_data(image, 0, game, built)

    def test_data_check_requires_relocated_pointer_to_empty_string(self):
        game = Xbe.__new__(Xbe)
        game.sections = [Section('.data', 0x4222d0, 0x38c0, 0, 0x38c0, 0),
                         Section('.rdata', 0x3e93e8, 2, 0x38c0, 2, 0)]
        game.data = bytes(0x38bc) + struct.pack('<I', 0x3e93e8) + b'\0x'
        built = Xbe.__new__(Xbe)
        built.sections = game.sections
        built.data = game.data
        image = SimpleNamespace(fields={0x4222d0: True, 0x425b8c: True}, fields_in=lambda a, b: image.fields)
        with patch('builtins.print'):
            direct.check_data(image, 0, game, built)
            image.fields[0x425b8c] = False
            with self.assertRaisesRegex(SystemExit, 'missing pointer relocation'):
                direct.check_data(image, 0, game, built)
            image.fields[0x425b8c] = True
            built.data = game.data[:0x38bc] + struct.pack('<I', 0x3e93e9) + b'\0x'
            with self.assertRaisesRegex(SystemExit, 'empty string'):
                direct.check_data(image, 0, game, built)

    def test_segment_only_the_named_global_definitions(self):
        text = 'extern float a;\nfloat a[1] = {0};\nint *b;\n    int *b;\n'
        seen = set()
        self.assertEqual(d3d.directives('device.cpp', text, {'a': 0x3d4930, 'b': 0x3d83c8}, seen),
                         'extern float a;\n#pragma data_seg("D3D_A$003d4930")\nfloat a[1] = {0};\n'
                         '#pragma bss_seg("D3D_ZI$003d83c8")\nint *b;\n    int *b;\n')
        self.assertEqual(seen, {'a', 'b'})

    def test_error_report_shares_only_the_newline_with_the_runtime(self):
        source = ('void __stdcall gpu_error_report()\n{\n    d3d_debug_print(ERROR_LINE_END_TEXT);\n'
                  '    d3d_debug_print(ERROR_HEADING_TEXT);\n}\n')
        text = d3d.directives('sdk/d3d8/gpu/error.cpp', source, {}, set())
        self.assertLess(text.index('.rdata'), text.index('return ERROR_LINE_END_TEXT'))
        self.assertLess(text.index('return ERROR_LINE_END_TEXT'), text.index('D3D_G'))
        self.assertIn('d3d_debug_print(line_end())', text)
        self.assertIn('d3d_debug_print(ERROR_HEADING_TEXT)', text)
        self.assertEqual(d3d.directives('other.cpp', source, {}, set()), source)

    def test_decorated_rows_and_overloads(self):
        table = {'?x@@YAXXZ': 1, 'x': 2, 'XnIpAddr::XnIpAddr': 3}
        self.assertEqual(direct.destination('?x@@YAXXZ', table), '?x@@YAXXZ')
        self.assertEqual(direct.destination('??0XnIpAddr@@QAE@XZ', table), 'XnIpAddr::XnIpAddr')
        self.assertIsNone(direct.destination('??0XnIpAddr@@QAE@ABV0@@Z', table))

    def test_generated_symbols_are_renamed_only_for_their_own_source(self):
        self.assertEqual(sdkorder.renamed('sdk/dsound/memory.cpp', '_$E1'), '_$E11')
        self.assertEqual(sdkorder.renamed('sdk/dsound/heap.cpp', '_$E1'), '_$E12')
        self.assertEqual(sdkorder.renamed('src/memory.cpp', '_$E1'), '_$E1')
        self.assertEqual(sdkorder.renamed('sdk/dsound/reverb.cpp', '__real@47800000'), '__real@47800000$DSOUND')


def whole(data=bytes(32), section='.data'):
    xbe = Xbe.__new__(Xbe)
    xbe.base = 0x10000
    xbe.data = bytearray(0x200) + data
    xbe.sections = [Section(section, 0x11000, len(data), 0x200, len(data), 0)]
    return xbe


class WholeFile(unittest.TestCase):
    def test_every_byte_except_the_signature_and_linked_pe_fields(self):
        game, built = whole(), whole()
        game.data[4:0x104] = b'\x01' * 256
        game.data[0x13c:0x148] = b'\x02' * 12
        direct.compare(game, built)
        for offset in (0x104, 0x13b, 0x148, 0x180, 0x1ff, 0x200, 0x21f):
            built.data[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaisesRegex(SystemExit, 'differs at'):
                direct.compare(game, built)
            built.data[offset] ^= 1
        built.data.append(0)
        with self.assertRaisesRegex(SystemExit, 'file sizes differ'):
            direct.compare(game, built)
        built.data.pop()
        built.data[4] = 1
        with self.assertRaisesRegex(SystemExit, 'blank signature'):
            direct.compare(game, built)

    def test_the_pe_size_and_checksum_are_checked_even_if_the_builder_agrees(self):
        game, built = whole(), whole()
        game.data[4:0x104] = b'\x01' * 256
        with patch('direct.imagebld.prepare', return_value=()), patch('direct.executable.write') as write:
            write.return_value = bytes(built.data)
            direct.check_link(None, game, built)
            for offset in range(0x13c, 0x148):
                field = 'linked base' if offset < 0x140 else 'PE image size' if offset < 0x144 else 'PE checksum'
                game.data[offset] ^= 0x5a
                with self.subTest(offset=offset), self.assertRaisesRegex(SystemExit, field + ' differs') as refused:
                    direct.check_link(None, game, built)
                self.assertNotRegex(str(refused.exception), '(?i)5a|90')
                game.data[offset] ^= 0x5a

    def test_only_a_build_under_wine_ends_before_the_whole_file(self):
        parts = 'check_readonly', 'check_code', 'check_data'
        for driver, changed, last in ((b'wibo a', {}, 'check_link'), (b'wibo a', {'.data': 3}, None),
                                      (b'wine a', {}, 'check_wine'), (b'wine a', {'.data': 3}, 'check_wine')):
            with self.subTest(driver=driver, changed=changed), redirect_stdout(StringIO()) as said, \
                    patch.multiple(direct, sections=Mock(return_value=changed), check_link=DEFAULT, check_wine=DEFAULT,
                                   **dict.fromkeys(parts, DEFAULT)) as called:
                if last:
                    direct.check_file(None, 0, [], whole(), whole(), driver)
                else:
                    with self.assertRaisesRegex(SystemExit, '3 loaded bytes differ'):
                        direct.check_file(None, 0, [], whole(), whole(), driver)
                self.assertEqual([name for name in (*parts, 'check_link', 'check_wine') if called[name].called],
                                 [*parts, *([last] if last else [])])
                self.assertEqual('every file byte' in said.getvalue(), last == 'check_link')

    def test_the_file_is_the_image_builders_output(self):
        game, built = whole(), whole()
        with patch('direct.imagebld.prepare', return_value=()), patch('direct.executable.write') as write:
            write.return_value = bytes(built.data)
            direct.check_link(None, game, built)
            built.data[0x140] = 1
            with self.assertRaisesRegex(SystemExit, 'builder output'):
                direct.check_link(None, game, built)
            built.data[0x140] = 0
            built.data[-1] = 1
            write.return_value = bytes(built.data)
            with self.assertRaisesRegex(SystemExit, 'data differs'):
                direct.check_link(None, game, built)

    def test_a_moved_section_fails_even_with_the_same_bytes(self):
        game, built = whole(), whole()
        built.sections[0] = built.sections[0]._replace(start=0x12000)
        with self.assertRaisesRegex(SystemExit, 'section order'):
            direct.compare(game, built)
