"""Source and build table checks."""

import os
import stat
import tempfile
import unittest
from pathlib import Path

import lint
from lint import Tree

TREE = Tree({0x2d4590, 0x220000}, {'src/a.cpp': [('TEXT_17', True), ('VALUE_3', False), ('SAVE_PATH_TEXT', True),
                                                 ('SAVE_PATH', True), ('ROWS', False)]})


def found(rule, text, path='src/a.cpp'):
    """Line numbers reported by a single rule."""
    return [line for line, _ in getattr(lint, rule)(lint.read(path, text), TREE)]


class Selectors(unittest.TestCase):
    def test_ids_at_their_uses(self):
        source = ('action = 0x47;\n'
                  'if (state->action_next == 71) return;\n'
                  'if (unit_move_action(current_unit, next) != 0x72) return;\n'
                  'if (unit_action_is_not(current_unit, 0xb9)) return;\n'
                  'player_keyed_rumble(\n    1, move, key);\n'
                  'blow.stance = 7;\n'
                  '#define ACTION_22 0x22\n')
        self.assertEqual(found('selectors', source), [1, 2, 3, 4, 6, 7, 8])

    def test_reverse_comparisons_and_action_lookups(self):
        source = ('if (0x47 == state->action_before) return;\n'
                  'if (7 != state->blow.stance) return;\n'
                  'switch (unit_move_action(unit, move)) { case 0x72: break; }\n'
                  'if (0x47 == strike->kind || 0.7 == action_scale) return;\n')
        self.assertEqual(found('selectors', source), [1, 2, 3])

    def test_nested_switches_do_not_share_a_table(self):
        source = ('switch (state->action) {\n'
                  'case 0x47:\n'
                  '    switch (strike->kind) { case 0x47: break; }\n'
                  '    break;\n'
                  'case 72: break;\n'
                  '}\n')
        self.assertEqual(found('selectors', source), [2, 5])

    def test_selector_argument_and_nested_lookups(self):
        source = ('if (unit_move_action(unit, unit_move_next(unit, move)) == 0x47) return;\n'
                  'unit_action_is_not(character_at(i), 0xb9);\n'
                  'unit_action_listed(unit, lookup(i, j), 0xaa);\n'
                  'unit_action_listed(unit, 71, ACTION_IDLE);\n'
                  'if (state->decision.snapshot.previous_action[1] == 0x45) return;\n'
                  'if ((action) == (0x47)) return;\n'
                  'if (7 != character_states[i].action_next) return;\n')
        self.assertEqual(found('selectors', source), [1, 2, 3, 5, 6, 7])

    def test_cases_belong_to_the_nearest_switch(self):
        source = ('switch (unit_move_action(unit, unit_move_next(unit, move))) {\n'
                  'case 0x47: {\n'
                  '    switch (kind) { case 3: break; }\n'
                  '    case 0x48: break;\n'
                  '}\n'
                  'case 0x49: break;\n'
                  '}\n'
                  'switch (index + state->action) { case 3: break; }\n'
                  'switch (kind) { case 4: switch ((blow.stance)) { case 5: break; } case 6: break; }\n'
                  'switch (get_move(unit, i)->action) { case 7: break; }\n')
        self.assertEqual(found('selectors', source), [2, 4, 6, 9, 10])

    def test_action_aliases_and_unrelated_button_ids(self):
        source = ('#define ACTION_6a 0x6a\n'
                  '#define ACTION_A0 0xa0\n'
                  '#define ACTION_BF 0xbf\n'
                  '#define ACTION_0x45 0x45\n'
                  '#define ACTION_A 3\n'
                  '#define ACTION_B 2\n'
                  '#define ACTION_FACE 0x01\n'
                  '#define FADE_KEPT_ACTION 0xaa\n'
                  'if (move->action == FADE_KEPT_ACTION) return;\n'
                  '#define GROUP_COMMAND_TEST_ACTION 23\n'
                  'if (kind == GROUP_COMMAND_TEST_ACTION) return;\n')
        self.assertEqual(found('selectors', source), [1, 2, 3, 4, 8])

    def test_other_uses_of_the_same_number(self):
        source = ('// action = 0x47\n'
                  'const char *text = "action == 71";\n'
                  'enum Action { ACTION_PARRY = 0x47 };\n'
                  'action = ACTION_PARRY;\n'
                  'if (strike->kind == 0x47) return;\n'
                  'if (lookup(71) == action || scale(action) == 7) return;\n'
                  'if (unit_move_action(unit, move) == ACTION_PARRY && test(0) == 1) return;\n'
                  'player_move_rumble(PLAYER_RUMBLE_CLASH, 1);\n')
        self.assertEqual(found('selectors', source), [])
        self.assertEqual(found('selectors', 'action = 71;', 'sdk/file.cpp'), [])


class Slashes(unittest.TestCase):
    def test_line_comments(self):
        self.assertEqual(found('slashes', 'int a; // count\n// first\n// second\n'), [])
        self.assertEqual(found('slashes', '; assembly comment\n', 'src/a.asm'), [])

    def test_block_comments(self):
        self.assertEqual(found('slashes', 'int a; /* count */\n  /* first\n   * second */\n'), [1, 2])

    def test_comment_delimiters_in_strings_and_comments(self):
        self.assertEqual(found('slashes', 'char *s = "/* // */";\n// /* example */\n'), [])

    def test_only_continued_defines_allow_block_comments(self):
        source = ('#define A(x) /* scale */ \\\n'
                  '    /* twice */ \\\n'
                  '    (2 * (x))\n'
                  '/* outside */\n'
                  '#define B 1 /* one */\n'
                  '#if B \\\n'
                  '    /* condition */ && A(2)\n')
        self.assertEqual(found('slashes', source), [4, 5, 7])

    def test_line_splice_in_comment(self):
        self.assertEqual(found('slashes', '#define A(x) \\\n    // scale \\\n    ((x) * 2)\n'), [2])


class Opening(unittest.TestCase):
    def test_a_capital(self):
        self.assertEqual(found('opening', '// The table\nint a;\n'), [1])

    def test_lower_case(self):
        self.assertEqual(found('opening', '// the table\nint a;\n'), [])

    def test_a_name_keeps_its_case(self):
        self.assertEqual(found('opening', '// D3DDevice_Swap waits\n\n// XAPI waits\n\n// `Unit` is it\n'
                                          'struct Unit;\n// @hack link: kept\n'), [])

    def test_a_name_the_code_doesnt_spell(self):
        self.assertEqual(found('opening', "// Ethernet's header\n// Unit.matrices: three\nint a;\n"), [])

    def test_an_ordinary_word(self):
        self.assertEqual(found('opening', '// Returns it\n\n// When set\nint a;\n'), [1, 3])
        self.assertEqual(found('opening', '//\n// The table\n'), [2])

    def test_trailing_comment_is_separate(self):
        self.assertEqual(found('opening', 'int a; // count\n// The index\nint i;\n'), [2])


class Period(unittest.TestCase):
    def test_a_period(self):
        self.assertEqual(found('period', '// the table.\n// its end.\n'), [2])

    def test_no_period(self):
        self.assertEqual(found('period', '// the table, e.g. this one: 1.5\n// and so on...\n'), [])
        self.assertEqual(found('period', '    // the table.\n    // one entry per level\n'), [])

    def test_period_before_a_separate_comment(self):
        self.assertEqual(found('period', 'int a; // count.\n// index\nint i;\n'), [1])


class Matching(unittest.TestCase):
    def test_multiline(self):
        self.assertEqual(found('matching', '  // this cast\n  // matches the\n  // original\n'), [2])

    def test_how_it_was_matched(self):
        for said in ('the cast matches the original', 'with a local copy 21 lines differ',
                     'written plainly it differs in 3 instructions', 'the load comes first, 3 lines',
                     'batch 12 found it', 'round 46', 'tools/spell.py says so', 'seen 2026-12-09'):
            with self.subTest(said=said):
                self.assertEqual(len(found('matching', f'// {said}\n')), 1)
        for said in ("with one loop it doesn't match", 'the original bytes match only this way', 'a non-matching copy'):
            with self.subTest(said=said):
                self.assertEqual(len(found('matching', f'// {said}\n')), 1)

    def test_key_comparison(self):
        self.assertEqual(found('matching', "// a negative key matches any item\n"
                                           "// stop at the first item that doesn't match its key\n"), [])

    def test_what_the_code_does(self):
        self.assertEqual(found('matching', '// the box has 12 lines, 16 bytes per vertex\n'
                                           '// the original header takes 32 bytes\n'), [])


class Width(unittest.TestCase):
    def test_a_long_line_of_a_comment(self):
        self.assertEqual(found('width', '// ' + 'x' * 77 + '\n'), [])
        self.assertEqual(found('width', '// ' + 'x' * 78 + '\nint a;\n'), [1])
        self.assertEqual(found('width', '// a\n// ' + 'x' * 78 + '\n'), [2])

    def test_a_long_line_of_code(self):
        self.assertEqual(found('width', 'int a = ' + '1 + ' * 30 + '1;\n// short\n'), [])


class Addresses(unittest.TestCase):
    def test_an_address_in_a_comment(self):
        self.assertEqual(found('addresses', '// the table at 0x2d4590\n'), [1])

    def test_an_address_in_code(self):
        self.assertEqual(found('addresses', 'int *a = (int *)0x002d4590;\nint *b = (int *)2966928;\n'), [1, 2])

    def test_a_round_number_is_no_address(self):
        self.assertEqual(found('addresses', 'int mask = 0x00220000;\nint b = 0x2d4591;\n'), [])


class Marks(unittest.TestCase):
    def test_a_mark(self):
        self.assertEqual(found('marks', 'int a;\n// @called 0x1000\nvoid f(void);\n'), [2])

    def test_no_mark(self):
        self.assertEqual(found('marks', '// called by f, data of g\n'), [])


class Names(unittest.TestCase):
    def test_an_address_in_a_name(self):
        self.assertEqual(found('names', 'int table_40400c;\n// see unknown_382b0f\nint fun_2d4590_init;\n'),
                         [1, 2, 3])

    def test_a_placeholder(self):
        self.assertEqual(found('names', 'int fun_2d4590(void);\nint dat_db9c6e;\nint unread_da4768;\nshort unk_27ac;\nchar pad_2a[2];\n'
                                        'int d3d8_device, effect_impact_draw, c118;\n// C4700\n'
                                        'char *s = "table_40400c";\n'), [])


class Taken(unittest.TestCase):
    def test_placeholders_and_string_suffix(self):
        self.assertEqual(found('taken', 'int a;\nconst char *p = TEXT_17;\nint n = VALUE_3;\n'
                                        'const char *q = SAVE_PATH;\nconst char *r = SAVE_PATH_TEXT;\n'
                                        'int rows = ROWS;\n'), [2, 3, 4])

    def test_a_comment_or_string_cannot_use_a_macro(self):
        file = lint.read('src/a.cpp', '// ROWS\nconst char *s = "ROWS";\nint n = MAX_ROWS;\n')
        issues = list(lint.taken(file, Tree(set(), {file.path: [('ROWS', False)]})))
        self.assertEqual(len(issues), 1)
        self.assertIn('unused macro ROWS', issues[0][1])

    def test_another_sources_macros(self):
        self.assertEqual(found('taken', 'const char *p = TEXT_17;\n', 'src/b.cpp'), [])


class Tags(unittest.TestCase):
    def test_a_tag_without_its_kind(self):
        self.assertEqual(found('tags', '// @hack: the cast keeps the load\n// @bug overflow: the count wraps\n'),
                         [1, 2])

    def test_a_hack_that_records_an_experiment(self):
        self.assertEqual(found('tags', '// @hack spelling: the count in a local, which keeps it in esi\nint a;\n'), [1])
        self.assertEqual(found('tags', '  // count\n  // @hack spelling: local copy\n  // keeps it in esi\n'), [2])
        self.assertEqual(found('tags', '// @hack spelling: copies the count before testing it\n'
                                       '// @bug memory: eax can index past the table\nint a;\n'), [])

    def test_a_tag_with_its_kind(self):
        self.assertEqual(found('tags', '// @bug arithmetic: the count wraps at 256\n'
                                       '// @hack link: nothing calls it\n'), [])

    def test_assembly_and_its_tag(self):
        self.assertEqual(found('tags', '; @asm name: the runtime ships lldiv.asm\n', 'src/a.asm'), [])
        self.assertEqual(found('tags', '// @asm opcode: sfence\nint a;\n'), [])
        self.assertEqual(found('tags', '; @asm\n', 'src/a.asm'), [1])
        self.assertEqual(found('tags', '; @asm the loop is unrolled by hand\n', 'src/a.asm'), [1])


class Includes(unittest.TestCase):
    def test_in_order(self):
        self.assertEqual(found('includes', '#include <math.h>\n#include <stdio.h>\n#include "camera/rig.h"\n'
                                           '#include "camera/rig_mode.h"\n#include "unit/unit.h"\n'
                                           'int t[] = {\n#include "camera/rig/t.inc"\n};\n'), [])

    def test_local_header_before_system_header(self):
        self.assertEqual(found('includes', '#include "camera/rig.h"\n#include <stdio.h>\n'), [2])

    def test_order_within_a_group(self):
        self.assertEqual(found('includes', '#include "unit/unit.h"\n#include "camera/rig.h"\n'), [])
        self.assertEqual(found('includes', '#include <stdio.h>\n#include <math.h>\n'), [])

    def test_an_include_in_a_comment(self):
        self.assertEqual(found('includes', '#include "unit/unit.h"\n// #include "camera/rig.h"\n'), [])


class Format(unittest.TestCase):
    def run_formatter(self, script):
        with tempfile.TemporaryDirectory() as scratch:
            program = Path(scratch) / 'clang-format'
            program.write_text('#!/bin/sh\n[ "$1" = --dry-run ] && [ "$2" = --Werror ] || exit 2\n' + script)
            program.chmod(program.stat().st_mode | stat.S_IXUSR)
            return list(lint.formatted(['src/a.cpp', 'src/b.cpp'], str(program)))

    def test_one_error_per_line(self):
        changed = self.run_formatter('for at in 5 9; do\n'
                                     '    echo "src/a.cpp:3:$at: error: code should be clang-formatted" >&2\n'
                                     '    echo "int  n;" >&2\n'
                                     '    echo "    ^" >&2\n'
                                     'done\nexit 1\n')
        self.assertEqual(changed, [('src/a.cpp', 3)])

    def test_clean_source(self):
        self.assertEqual(self.run_formatter('exit 0\n'), [])

    def test_invalid_configuration(self):
        with self.assertRaisesRegex(SystemExit, 'unknown key'):
            self.run_formatter('echo ".clang-format:1:1: error: unknown key" >&2\nexit 1\n')

    def test_style_error_does_not_hide_a_tool_failure(self):
        with self.assertRaisesRegex(SystemExit, 'cannot open'):
            self.run_formatter('echo "src/a.cpp:3:5: error: code should be clang-formatted" >&2\n'
                               'echo "cannot open src/b.cpp" >&2\nexit 1\n')

    def test_silent_failure(self):
        with self.assertRaisesRegex(SystemExit, 'status 1'):
            self.run_formatter('exit 1\n')


class Tables(unittest.TestCase):
    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory()
        self.home = os.getcwd()
        os.chdir(self.scratch.name)
        os.makedirs('config')
        os.makedirs('src')
        Path('src/a.cpp').write_text('const char *name = NAME_TEXT;\n')
        Path('config/symbols.txt').write_text('0x00011000 f\n')
        Path('config/splits.txt').write_text('src/a.cpp\n    .text 0x00011000 0x00011010\n')
        Path('config/data.txt').write_text('src/a.cpp NAME_TEXT 0x00012000 3\n')
        Path('config/layout.txt').write_text('code 0x00011000 0x00011010\n')
        Path('config/stub.txt').write_text('src/a.cpp ' + '0' * 64 + '\n')
        Path('config/reals.txt').write_text('0x00012000 4 8\n')
        settings = Path('config/xbe.toml')
        settings.write_bytes((Path(__file__).resolve().parents[1] / settings).read_bytes())

    def tearDown(self):
        os.chdir(self.home)
        self.scratch.cleanup()

    def test_tables_that_agree(self):
        self.assertEqual(lint.tables(), [])

    def test_stale_macro_row(self):
        Path('config/data.txt').write_text('src/a.cpp OLD_NAME_TEXT 0x00012000 3\n')
        tree = Tree(lint.placed(), lint.named())
        path = Path('src/a.cpp')
        self.assertEqual(lint.problems(str(path), path.read_text(), tree),
                         [(1, 'taken', 'unused macro OLD_NAME_TEXT in config/data.txt')])

    def test_macro_for_unlisted_source(self):
        Path('config/data.txt').write_text('src/b.cpp TEXT_1 0x00012000 3\n')
        self.assertEqual(len(lint.tables()), 1)

    def test_missing_source(self):
        os.remove('src/a.cpp')
        self.assertEqual(len(lint.tables()), 1)

    def test_unlisted_source(self):
        Path('src/b.cpp').touch()
        self.assertIn('unlisted source src/b.cpp', lint.tables()[0])

    def test_digest_coverage(self):
        Path('config/stub.txt').write_text('src/b.cpp ' + '0' * 64 + '\n')
        issues = lint.tables()
        self.assertEqual(len(issues), 2)
        self.assertIn('missing digest for src/a.cpp', issues[0])
        self.assertIn('no ranges for src/b.cpp', issues[1])

    def test_layout_ranges(self):
        Path('config/layout.txt').write_text('code 0x00011000 0x00011010\ndata 0x00012000 0x00012001\n')
        self.assertIn('layout.txt:2', lint.tables()[0])

    def test_constant_layout(self):
        for text in ('', '0x00012000 3', '0x00012000 4 8\n0x00012004 4'):
            with self.subTest(text=text):
                Path('config/reals.txt').write_text(text)
                self.assertIn('reals.txt', lint.tables()[0])

    def test_missing_image_settings(self):
        Path('config/xbe.toml').write_text('')
        self.assertIn('xbe.toml', lint.tables()[0])

    def test_duplicate_symbol(self):
        Path('config/symbols.txt').write_text('0x00011000 f\n0x00011010 f\n')
        self.assertEqual(len(lint.tables()), 1)
        self.assertEqual(lint.placed(), {0x11000, 0x11010})


if __name__ == '__main__':
    unittest.main()
