"""Start with matching images and change one detail per verifier test."""

import struct
import unittest
from types import SimpleNamespace

from config import Macro, Symbol
from gathered import gathered
from image import THREAD_DATA, Image, Placed, Section
from inserted import library
from probes import Probes
from things import Built
from verify import Proof
from xbe import Section as GameSection
from xbe import Xbe

# Code, constants and data start at the addresses below. The image
# builder adds MOVED to each absolute address in the build.
OURS, GAME, MOVED = (0x1000, 0x2000, 0x3000), (0x11000, 0x12000, 0x13000), 0x400
LITERAL, OTHER, CONSTANT = '??_C@_03KJNHGLDB@abc?$AA@', '??_C@_03PKOAEEFI@abd?$AA@', '__real@3f800000'
F, G, D, E = '?f@@YAXXZ', '?g@@YAXXZ', '?d@@3PAHA', '?e@@3PAHA'
# A field in f is either an absolute address (True) or a relative call displacement
# (False). The keys are byte offsets.
FIELDS = {0x01: False, 0x06: True, 0x0b: True, 0x11: True, 0x16: True}
# The probe for f records a call to g and references to d, a string,
# a constant and static s, which sits 0x20 bytes past d.
NAMED = [(G, 0, True), (D, 0, False), (LITERAL, 0, False), (CONSTANT, 0, False), ('_s', 0, False)]
TABLE = [Symbol(0x11000, 'f', ''), Symbol(0x11020, 'g', ''), Symbol(0x13000, 'd', ''), Symbol(0x13010, 'e', '')]


def word(value):
    return struct.pack('<I', value & 0xffffffff)


def sections(places, named=None, at=None):
    """Build the code, constants and data sections at the given addresses.

    f calls g, loads d, pushes a string, loads a constant and reads static s.
    Pass named to change the targets or at to move the last load.
    """
    text, rdata, data = places
    g, d, literal, constant, s = named or (text + 0x20, data, rdata, rdata + 8, data + 0x20)
    code = (b'\xe8' + word(g - (text + 5)) + b'\xa1' + word(d) + b'\x68' + word(literal) + b'\xd9\x05' + word(constant)
            + b'\xa1' + word(s) + b'\xc3').ljust(0x20, b'\xcc') + b'\xc3'
    constants = b'abc\0abd\0' + struct.pack('<f', 1.0)
    values = struct.pack('<4I', 1, 2, 3, 4) + bytes(16) + struct.pack('<I', 7)
    return [bytearray(code.ljust(0x100, b'\xcc')), bytearray(constants.ljust(0x100, b'\0')), bytearray(values.ljust(0x100, b'\0'))]


def moved(held, by=MOVED, fields=FIELDS):
    """Copy the sections and rebase f's absolute addresses by the given delta."""
    held = [bytearray(part) for part in held]
    for at, absolute in fields.items():
        if absolute:
            held[0][at:at + 4] = word(struct.unpack_from('<I', held[0], at)[0] + by)
    return held


def ours(more=(), fields=FIELDS):
    """Build a map with decorated names for f, g, d, e, the literals and
    the constant, plus any extra symbols in more.
    """
    image = Image.__new__(Image)
    image.base = 0
    image.sections = [Section(name, start, 0x100, 0x100 * index, 0x100, 0)
                      for index, (name, start) in enumerate(zip(('.text', '.rdata', '.data'), OURS))]
    image.symbols = sorted([Placed(0x1000, F, True), Placed(0x1020, G, True), Placed(0x2000, LITERAL, False),
                            Placed(0x2004, OTHER, False), Placed(0x2008, CONSTANT, False), Placed(0x3000, D, False),
                            Placed(0x3010, E, False), *more])
    image.starts = [placed.address for placed in image.symbols]
    image.code = [(0x1000, 0x1040)]
    image.numbers = {}
    image.directories = [(0, 0)] * 16
    image.fields = {0x1000 + at: absolute for at, absolute in fields.items()}
    image.field_list = sorted(image.fields)
    return image


def executable(held, places, base):
    xbe = Xbe.__new__(Xbe)
    xbe.data = b''.join(bytes(part) for part in held)
    xbe.base = base
    xbe.sections = [GameSection(name, start, 0x100, 0x100 * index, 0x100, 0)
                    for index, (name, start) in enumerate(zip(('.text', '.rdata', '.data'), places))]
    return xbe


def game(held=None):
    return executable(held or sections(GAME), GAME, 0x10000)


def built(held=None):
    return Built(executable(held or moved(sections(OURS)), [place + MOVED for place in OURS], 0x10000), MOVED)


def lines(image=None, mine=None, theirs=None, table=TABLE, named=NAMED, own=frozenset(), listed=None, sizes=None,
          texts=()):
    """Run the verifier with optional symbol sizes and data.txt entries."""
    probed = Probes(sizes or {D: 16, E: 16}, {D: 4, E: 16}, {F: [named], G: [[]]})
    return [line for line, _ in Proof(image or ours(), built(mine), game(theirs), table, list(texts), {}, probed, own,
                                      listed).verdicts()]


def verdicts(*arguments, **named):
    """Index the verifier results by symbol name."""
    return {line.split()[1].rstrip(':'): line.split()[0] for line in lines(*arguments, **named)}


class Verify(unittest.TestCase):
    def test_inserted_file_can_reuse_tls_addresses(self):
        image = ours([Placed(0x3020, '_thread', False), Placed(0x3024, '_unlisted', False)])
        image.sections[-1] = image.sections[-1]._replace(size=0x20, stored=0x20)
        image.sections.append(Section('.tls', 0x3020, 4, 0x220, 4, 0))
        image.sections.append(Section('extra', 0x3024, 4, 0x224, 4, 0))
        result = verdicts(image)
        self.assertNotIn('thread', result)
        self.assertEqual(result['unlisted'], 'DIFFER')

    def test_the_same_world_matches(self):
        self.assertEqual(set(verdicts().values()), {'MATCH'})

    def test_a_byte_differs(self):
        theirs = sections(GAME)
        theirs[0][0x1a] = 0x90
        self.assertEqual(verdicts(theirs=theirs)['f'], 'DIFFER')

    def test_a_report_names_the_place_without_the_games_bytes(self):
        theirs = sections(GAME)
        theirs[0][0x1a] = 0x90
        said = next(line for line in lines(theirs=theirs) if line.startswith('DIFFER f'))
        self.assertIn('the byte at +0x1a', said)
        self.assertNotRegex(said, '(?i)0x90|0xcc')
        # The map's name for a literal spells out its text.
        theirs = sections(GAME)
        theirs[1][1] ^= 1
        said = next(line for line in lines(theirs=theirs) if line.startswith('DIFFER f'))
        self.assertIn('literal at 0x00002000', said)
        self.assertNotIn('abc', said)

    def test_tables_that_the_linker_gathers_name_no_value(self):
        words = [struct.pack('<2I', first, 0) for first in (0x5a, 0x6b)]
        ours, theirs = (SimpleNamespace(read=lambda start, size, held=held: held[:size]) for held in words)
        comparison = SimpleNamespace(things=None, built=ours, game=theirs, image=SimpleNamespace(fields={}))
        said = gathered(comparison, SimpleNamespace(address=0, size=8), 0x13000, 0x13008, None)
        self.assertRegex(said, 'first word')
        self.assertNotRegex(said, '(?i)5a|6b')
        things = SimpleNamespace(row_at={0x11000: 'f'}, ours=lambda name: 0x1000, built=SimpleNamespace(moved=MOVED))
        held = struct.pack('<4I', 1, 2, 0x5a, 0x1400)
        self.assertIsNone(library(things, held, struct.pack('<4I', 1, 2, 0x5a, 0x11000)))
        for number, address in (0x6b, 0x11000), (0x5a, 0x11020):
            said = library(things, held, struct.pack('<4I', 1, 2, number, address))
            self.assertIn('its pair 0', said)
            self.assertNotRegex(said, '(?i)5a|6b|11020')

    def test_a_call_names_another_function(self):
        theirs = sections(GAME, (0x11030, 0x13000, 0x12000, 0x12008, 0x13020))
        self.assertEqual(verdicts(theirs=theirs)['f'], 'DIFFER')

    def test_a_load_names_another_place_in_the_datum(self):
        theirs = sections(GAME, (0x11020, 0x13004, 0x12000, 0x12008, 0x13020))
        self.assertEqual(verdicts(theirs=theirs)['f'], 'DIFFER')

    def test_a_load_names_another_place_another_datum_explains(self):
        # In both images f reads 16 bytes before e. That is d in the build and d+4 in
        # the game, so the load can match only as a reference to e.
        table = TABLE[:3] + [Symbol(0x13014, 'e', '')]
        theirs = sections(GAME, (0x11020, 0x13004, 0x12000, 0x12008, 0x13040))
        theirs[2][0x40:0x44] = word(7)
        self.assertEqual(verdicts(theirs=theirs, table=table)['f'], 'DIFFER')
        self.assertEqual(verdicts(theirs=theirs, table=table, named=NAMED + [(E, 0, False)])['f'], 'MATCH')

    def test_the_listing_names_what_the_field_holds(self):
        # The offset from e matches, but the listing identifies d as the
        # target. The game loads d+4, four bytes past that target.
        table = TABLE[:3] + [Symbol(0x13014, 'e', '')]
        theirs = sections(GAME, (0x11020, 0x13004, 0x12000, 0x12008, 0x13040))
        theirs[2][0x40:0x44] = word(7)
        named = NAMED + [(E, 0, False)]
        self.assertEqual(verdicts(theirs=theirs, table=table, named=named)['f'], 'MATCH')
        self.assertEqual(verdicts(theirs=theirs, table=table, named=named, listed={0x1006: (D, 0)})['f'], 'DIFFER')
        self.assertEqual(verdicts(listed={0x1006: (D, 0)})['f'], 'MATCH')

    def test_a_cleared_address_is_no_reference(self):
        # The load of d holds zero in both images. Only the image builder's two TLS words may.
        mine, theirs = moved(sections(OURS)), sections(GAME)
        mine[0][0x06:0x0a] = theirs[0][0x06:0x0a] = bytes(4)
        for listed in (None, {0x1006: (D, 0)}):
            with self.subTest(listed=listed):
                self.assertEqual(verdicts(mine=mine, theirs=theirs, listed=listed)['f'], 'DIFFER')

    def test_the_thread_data_template_addresses_are_cleared(self):
        mine, theirs = moved(sections(OURS)), sections(GAME)
        mine[2][8:16] = theirs[2][8:16] = bytes(8)
        image = ours()
        image.fields.update({0x3008: True, 0x300c: True})
        image.field_list = sorted(image.fields)
        self.assertEqual(verdicts(image=image, mine=mine, theirs=theirs)['d'], 'DIFFER')
        image.directories[THREAD_DATA] = (0x3008, 24)
        self.assertEqual(verdicts(image=image, mine=mine, theirs=theirs)['d'], 'MATCH')
        theirs[2][12] = 1
        self.assertEqual(verdicts(image=image, mine=mine, theirs=theirs)['d'], 'DIFFER')

    def test_the_listing_names_a_static(self):
        # The map omits static s, but the listing names it _s.
        self.assertEqual(verdicts(listed={0x1016: ('_s', 0)})['our'], 'MATCH')
        theirs = sections(GAME)
        theirs[2][0x20:0x24] = word(8)
        self.assertEqual(verdicts(theirs=theirs, listed={0x1016: ('_s', 0)})['f'], 'DIFFER')

    def test_wrong_symbol_cannot_repair_a_wrong_reference(self):
        table = TABLE[:3] + [Symbol(0x13014, 'e', '')]
        theirs = sections(GAME, (0x11020, 0x13004, 0x12000, 0x12008, 0x13040))
        theirs[2][0x20:0x24] = word(0)
        theirs[2][0x40:0x44] = word(7)
        for listed in (None, {0x1006: (D, 0)}, {0x1006: (E, 0)}):
            with self.subTest(listing=listed):
                self.assertEqual(verdicts(theirs=theirs, table=table, listed=listed)['f'], 'DIFFER')
        self.assertEqual(verdicts(theirs=theirs, table=table, listed={0x1006: (E, -16)})['f'], 'MATCH')

    def test_relative_call_checks_the_listed_symbol_and_addend(self):
        self.assertEqual(verdicts(listed={0x1001: (G, 0)})['f'], 'MATCH')
        self.assertEqual(verdicts(listed={0x1001: (G, 4)})['f'], 'DIFFER')
        self.assertEqual(verdicts(listed={0x1001: (F, 0)})['f'], 'DIFFER')

    def test_an_empty_listing_is_not_an_ordinary_verification(self):
        with self.assertRaisesRegex(SystemExit, 'no operands'):
            lines(listed={})

    def test_a_load_past_a_datum_it_names(self):
        # Both loads read d+0x10, one past d. Only the build places e there.
        table = TABLE[:3] + [Symbol(0x13040, 'e', '')]
        mine = moved(sections(OURS, (0x1020, 0x3010, 0x2000, 0x2008, 0x3020)))
        theirs = sections(GAME, (0x11020, 0x13010, 0x12000, 0x12008, 0x13020))
        self.assertEqual(verdicts(mine=mine, theirs=theirs, table=table)['f'], 'MATCH')
        named = [reference for reference in NAMED if reference[0] != D]
        self.assertEqual(verdicts(mine=mine, theirs=theirs, table=table, named=named)['f'], 'DIFFER')

    def test_a_string_literal_holds_other_bytes(self):
        theirs = sections(GAME)
        theirs[1][2] = ord('d')
        self.assertEqual(verdicts(theirs=theirs)['f'], 'DIFFER')

    def test_two_unreadable_literals_cannot_match(self):
        # The name declares 0x100 bytes, and eight bytes into the section neither image holds that many.
        long = '??_C@_0BAA@KJNHGLDB@abc?$AA@'
        image = ours()
        image.symbols = sorted(placed._replace(symbol=long) if placed.symbol == CONSTANT else placed
                               for placed in image.symbols)
        named = [(G, 0, True), (D, 0, False), (LITERAL, 0, False), (long, 0, False), ('_s', 0, False)]
        self.assertEqual(verdicts(image=image, named=named)['f'], 'DIFFER')

    def test_a_text_needs_a_reference_that_places_it(self):
        # f pushes "abc". The build also holds "abd", which nothing refers to.
        texts = [Macro('src/t.cpp', 'T_ABC', 0x12000, 3, 'text', ''), Macro('src/t.cpp', 'T_ABD', 0x12004, 3, 'text', '')]
        said = lines(texts=texts)
        self.assertIn('MATCH  T_ABC of src/t.cpp at 0x00012000', said)
        self.assertIn('ABSENT T_ABD of src/t.cpp at 0x00012004: no reference places its bytes there', said)
        # The same bytes at another address are not this text.
        theirs = sections(GAME)
        theirs[1][0x10:0x14] = b'abc\0'
        said = lines(theirs=theirs, texts=[texts[0]._replace(address=0x12010)])
        self.assertIn('ABSENT T_ABC of src/t.cpp at 0x00012010: no reference places its bytes there', said)
        self.assertIn('ABSENT T_ABC of src/t.cpp at 0x00012000: no reference places its bytes there',
                      lines(texts=[texts[0]._replace(length=2)]))

    def test_a_text_in_a_copy_the_map_does_not_name(self):
        # The map names no symbol at the literal. f's push still places its bytes.
        image = ours()
        image.symbols = [placed for placed in image.symbols if placed.symbol != LITERAL]
        image.starts = [placed.address for placed in image.symbols]
        text = Macro('src/t.cpp', 'T_ABC', 0x12000, 3, 'text', '')
        self.assertIn('MATCH  T_ABC of src/t.cpp at 0x00012000', lines(image=image, texts=[text]))
        self.assertIn('ABSENT T_ABC of src/t.cpp at 0x00012000: no reference places its bytes there',
                      lines(image=image, texts=[text._replace(length=4)]))
        theirs = sections(GAME)
        theirs[1][1] = ord('x')
        self.assertIn('ABSENT T_ABC of src/t.cpp at 0x00012000: no reference places its bytes there',
                      lines(image=image, theirs=theirs, texts=[text]))

    def assembled(self):
        """Give the string that f pushes the assembly label T_TEXT. Without its
        data.txt entry the verifier would count all eight bytes up to the next
        .rdata symbol.
        """
        image = ours()
        image.symbols = sorted(placed._replace(symbol='T_TEXT') if placed.symbol == LITERAL else placed
                               for placed in image.symbols if placed.symbol != OTHER)
        image.starts = [placed.address for placed in image.symbols]
        return image, [Macro('src/t.asm', 'T_TEXT', 0x12000, 3, 'text', '')]

    def test_a_text_an_assembly_source_takes(self):
        # The bytes after T_TEXT differ between images. They fall outside the string.
        image, texts = self.assembled()
        theirs = sections(GAME)
        theirs[1][4:8] = b'xyz\0'
        said = lines(image=image, theirs=theirs, texts=texts)
        self.assertIn('MATCH  f at 0x00011000', said)
        self.assertIn('MATCH  T_TEXT of src/t.asm at 0x00012000', said)
        self.assertFalse([line for line in said if 'T_TEXT at our' in line])

    def test_two_unreadable_strings_cannot_match(self):
        image, texts = self.assembled()
        texts[0] = texts[0]._replace(length=0x5000)
        said = lines(image=image, texts=texts)
        self.assertIn('ABSENT T_TEXT of src/t.asm at 0x00012000: string outside the original image', said)

    def test_a_text_an_assembly_source_takes_otherwise(self):
        image, texts = self.assembled()
        theirs = sections(GAME)
        theirs[1][1] = ord('x')
        said = lines(image=image, theirs=theirs, texts=texts)
        self.assertEqual({line.split()[1]: line.split()[0] for line in said}['f'], 'DIFFER')
        self.assertIn('ABSENT T_TEXT of src/t.asm at 0x00012000: no symbol of its name holds its bytes', said)

    def test_a_push_names_the_next_literal(self):
        mine = moved(sections(OURS, (0x1020, 0x3000, 0x2004, 0x2008, 0x3020)))
        self.assertEqual(verdicts(mine=mine)['f'], 'DIFFER')

    def test_a_constant_holds_another_number(self):
        theirs = sections(GAME)
        theirs[1][8:12] = struct.pack('<f', 2.0)
        self.assertEqual(verdicts(theirs=theirs)['f'], 'DIFFER')

    def test_an_address_the_image_builder_did_not_move(self):
        self.assertEqual(verdicts(mine=moved(sections(OURS), 0))['f'], 'DIFFER')

    def test_a_datum_differs(self):
        theirs = sections(GAME)
        theirs[2][12:16] = word(5)
        self.assertEqual(verdicts(theirs=theirs)['d'], 'DIFFER')

    def test_a_datum_in_another_section(self):
        xbe = game()
        xbe.sections[2] = xbe.sections[2]._replace(name='.bss')
        probed = Probes({D: 16, E: 16}, {D: 4, E: 16}, {F: [NAMED], G: [[]]})
        lines = Proof(ours(), built(), xbe, TABLE, [], {}, probed).verdicts()
        self.assertIn('DIFFER d at 0x00013000: ours is in .data, and the game keeps it in .bss', [line for line, _ in lines])

    def test_a_function_in_another_section(self):
        xbe = game()
        xbe.sections[0] = xbe.sections[0]._replace(name='XNET')
        probed = Probes({D: 16, E: 16}, {D: 4, E: 16}, {F: [NAMED], G: [[]]})
        lines = Proof(ours(), built(), xbe, TABLE, [], {}, probed).verdicts()
        self.assertIn('DIFFER g at 0x00011020: ours is in .text, and the game keeps it in XNET', [line for line, _ in lines])

    def test_the_game_goes_on_past_the_datum(self):
        theirs = sections(GAME)
        theirs[2][16:20] = word(9)
        self.assertEqual(verdicts(theirs=theirs, table=TABLE[:3] + [Symbol(0x13040, 'e', '')])['d'], 'DIFFER')

    def test_the_next_row_lies_inside_the_datum(self):
        self.assertEqual(verdicts(table=TABLE[:3] + [Symbol(0x13008, 'e', '')])['d'], 'DIFFER')

    def test_a_second_name_inside_a_datum(self):
        # Both images place e at d+8. The load at d+0x10 falls past e but within the
        # 0x20-byte range of d.
        table = TABLE[:3] + [Symbol(0x13008, 'e', '')]
        mine = moved(sections(OURS, (0x1020, 0x3010, 0x2000, 0x2008, 0x3020)))
        theirs = sections(GAME, (0x11020, 0x13010, 0x12000, 0x12008, 0x13020))
        sizes = {D: 0x20, E: 4}
        image = ours()
        image.symbols = sorted(placed._replace(address=0x3008) if placed.symbol == E else placed for placed in image.symbols)
        image.starts = [placed.address for placed in image.symbols]
        found = verdicts(image=image, mine=mine, theirs=theirs, table=table, sizes=sizes)
        self.assertEqual((found['d'], found['e'], found['f']), ('MATCH', 'MATCH', 'MATCH'))
        # Move e to byte offset 12 within d in the build.
        image.symbols = sorted(placed._replace(address=0x300c) if placed.symbol == E else placed for placed in image.symbols)
        image.starts = [placed.address for placed in image.symbols]
        self.assertIn('DIFFER d at 0x00013000: the game has e +0x8 inside it, at 0x00013008, and ours has it elsewhere',
                      lines(image=image, mine=mine, theirs=theirs, table=table, sizes=sizes))

    def test_the_game_goes_on_past_the_function(self):
        theirs = sections(GAME)
        theirs[0][0x1b] = 0x90
        self.assertEqual(verdicts(theirs=theirs)['f'], 'DIFFER')

    def test_a_row_the_map_lacks(self):
        self.assertEqual(verdicts(table=TABLE + [Symbol(0x11030, 'h', '')])['h'], 'ABSENT')

    def test_a_name_no_row_places(self):
        found = verdicts(table=[row for row in TABLE if row.name != 'd'])
        self.assertEqual((found['f'], found['d']), ('DIFFER', 'DIFFER'))

    def test_a_datum_nothing_names_and_no_row_places(self):
        self.assertEqual(verdicts(table=TABLE[:3])['e'], 'DIFFER')

    def test_a_datum_of_the_trees_own(self):
        # Only the build defines e. Nothing references it and no row places it.
        self.assertNotIn('e', verdicts(table=TABLE[:3], own={'e'}))
        self.assertEqual(verdicts(table=TABLE[:3], own={'g'})['e'], 'DIFFER')

    def test_no_rows(self):
        self.assertEqual(verdicts(table=[])['config/symbols.txt'], 'DIFFER')

    def test_folded_functions_stand_apart(self):
        table = TABLE[:2] + [Symbol(0x11020, 'f2', '')] + TABLE[2:]
        self.assertEqual(verdicts(image=ours([Placed(0x1030, '?f2@@YAXXZ', True)]), table=table)['g'], 'DIFFER')

    def test_a_static_and_its_bytes(self):
        self.assertEqual(verdicts()['our'], 'MATCH')
        theirs = sections(GAME)
        theirs[2][0x20:0x24] = word(8)
        self.assertEqual(verdicts(theirs=theirs)['f'], 'DIFFER')
        mine = sections(OURS)
        mine[2][0x23] = 1
        self.assertEqual(verdicts(mine=moved(mine))['f'], 'DIFFER')

    def test_a_row_the_map_omits_needs_the_compilers_name(self):
        # The probe of f names static s, and f reads it at this place.
        row = Symbol(0x13020, 's', '')
        for listed in (None, {0x1016: ('_s', 0)}):
            with self.subTest(listed=listed):
                self.assertEqual(verdicts(table=TABLE + [row], listed=listed)['s'], 'MATCH')
                found = lines(table=TABLE + [row._replace(name='unrelated')], listed=listed)
                self.assertIn('DIFFER unrelated at 0x00013020: the map omits it, and the compiler calls its place, '
                              'our 0x00003020, _s', [line for line in found if 'unrelated' in line][0])
                self.assertIn('MATCH  f at 0x00011000', found)
        # The listing's name for the operand counts for more than another name in the probe.
        table, named = TABLE + [row._replace(name='t')], NAMED + [('_t', 0, False)]
        self.assertEqual(verdicts(table=table, named=named)['t'], 'MATCH')
        self.assertEqual(verdicts(table=table, named=named, listed={0x1016: ('_s', 0)})['t'], 'DIFFER')

    def test_a_row_cannot_take_the_place_of_a_name_in_the_map(self):
        # The map names the table f reads. A row with another name stays absent from the map.
        image = ours([Placed(0x3020, '??_7T@@6B@', False)])
        found = lines(image=image, table=TABLE + [Symbol(0x13020, 'table_of_t', '')])
        self.assertIn('DIFFER table_of_t at 0x00013020: the map omits it, and names its place, our 0x00003020, ??_7T@@6B@',
                      found)

    def test_a_guard_takes_the_name_of_its_function_or_static(self):
        # f loads its static count at +0x24 and tests the guard at +0x20.
        # g loads its static total at +0x28.
        guard, count, total = '?$S1@?1??f@@YAXXZ@4IA', '?count@?BI@??f@@YAXXZ@4HA', '?total@?1??g@@YAXXZ@4HA'
        fields = {**FIELDS, 0x21: True}
        mine = sections(OURS, (0x1020, 0x3024, 0x2000, 0x2008, 0x3020))
        theirs = sections(GAME, (0x11020, 0x13024, 0x12000, 0x12008, 0x13020))
        mine[0][0x20:0x26] = b'\xa1' + word(0x3028) + b'\xc3'
        theirs[0][0x20:0x26] = b'\xa1' + word(0x13028) + b'\xc3'
        listed = {0x1006: (count, 0), 0x1016: (guard, 0), 0x1021: (total, 0)}

        def said(name, listed=listed):
            table = TABLE + [Symbol(0x13020, name, ''), Symbol(0x13024, 'count', ''), Symbol(0x13028, 'total', '')]
            return verdicts(image=ours(fields=fields), mine=moved(mine, fields=fields), theirs=theirs, table=table,
                            listed=listed)

        for name in ('count_guard', 'f_guard', guard):
            with self.subTest(name=name):
                found = said(name)
                self.assertEqual([found[row] for row in (name, 'count', 'total', 'f', 'g')], ['MATCH'] * 5)
        for name in ('g_guard', 'total_guard', 'counts_guard', 'count_2', 'guard'):
            with self.subTest(name=name):
                self.assertEqual(said(name)[name], 'DIFFER')
        swapped = said('count_guard', {**listed, 0x1006: (guard, 0), 0x1016: (count, 0)})
        self.assertEqual((swapped['count_guard'], swapped['count']), ('DIFFER', 'DIFFER'))

    def test_a_static_where_a_row_stands(self):
        theirs = sections(GAME, (0x11020, 0x13000, 0x12000, 0x12008, 0x13010))
        theirs[2][0x10:0x14] = word(7)
        self.assertEqual(verdicts(theirs=theirs, table=TABLE[:3] + [Symbol(0x13010, 'e', '')])['f'], 'DIFFER')

    def test_a_static_held_at_two_places(self):
        # In the build, f and g read the same static. In the game, g reads the same
        # value from a different address.
        fields = {**FIELDS, 0x21: True}
        mine, theirs = sections(OURS), sections(GAME)
        mine[0][0x20:0x26] = b'\xa1' + word(0x3020) + b'\xc3'
        theirs[0][0x20:0x26] = b'\xa1' + word(0x13028) + b'\xc3'
        theirs[2][0x28:0x2c] = word(7)
        self.assertEqual(verdicts(image=ours(fields=fields), mine=moved(mine, fields=fields), theirs=theirs)['g'], 'DIFFER')

    def test_a_static_past_the_end_of_another(self):
        # In the build, 0x3024 is both the end of the static at 0x3020
        # and the start of the next one. The game separates them.
        fields = {**FIELDS, 0x21: True, 0x26: True}
        mine, theirs = sections(OURS), sections(GAME)
        mine[0][0x20:0x2b] = b'\xa1' + word(0x3024) + b'\xa1' + word(0x3024) + b'\xc3'
        theirs[0][0x20:0x2b] = b'\xa1' + word(0x13024) + b'\xa1' + word(0x13040) + b'\xc3'
        self.assertEqual(verdicts(image=ours(fields=fields), mine=moved(mine, fields=fields), theirs=theirs)['g'], 'MATCH')

    def test_two_places_held_at_one(self):
        # In the game, f and g read the same static. In the build, g reads a second copy
        # of the value at 0x3030.
        fields = {**FIELDS, 0x21: True}
        mine, theirs = sections(OURS), sections(GAME)
        mine[0][0x20:0x26] = b'\xa1' + word(0x3030) + b'\xc3'
        mine[2][0x30:0x34] = word(7)
        theirs[0][0x20:0x26] = b'\xa1' + word(0x13020) + b'\xc3'
        self.assertEqual(verdicts(image=ours(fields=fields), mine=moved(mine, fields=fields), theirs=theirs)['g'], 'DIFFER')

    def test_a_static_at_the_end_of_the_games_section(self):
        # The static occupies the last four bytes of the game section. In the build,
        # four zero bytes separate it from the next symbol.
        theirs = sections(GAME, (0x11020, 0x13000, 0x12000, 0x12008, 0x130fc))
        theirs[2][0x20:0x24], theirs[2][0xfc:0x100] = bytes(4), word(7)
        image, own = ours([Placed(0x3028, '?h@@3HA', False)]), frozenset({'?h@@3HA'})
        self.assertEqual(verdicts(image=image, theirs=theirs, own=own)['f'], 'MATCH')
        mine = sections(OURS)
        mine[2][0x24] = 1
        self.assertEqual(verdicts(image=image, mine=moved(mine), theirs=theirs, own=own)['f'], 'DIFFER')

    def test_an_address_written_as_a_number(self):
        mine, theirs = sections(OURS), sections(GAME)
        for held in (mine, theirs):
            held[0][0x1a:0x20] = b'\xa1' + word(0x13010) + b'\xc3'
        self.assertEqual(verdicts(mine=moved(mine), theirs=theirs)['f'], 'DIFFER')
        # The immediate value happens to equal the address of g.
        for held in (mine, theirs):
            held[0][0x1a:0x20] = b'\xb9' + word(0x11020) + b'\xc3'
        self.assertEqual(verdicts(mine=moved(mine), theirs=theirs)['f'], 'MATCH')


if __name__ == '__main__':
    unittest.main()
