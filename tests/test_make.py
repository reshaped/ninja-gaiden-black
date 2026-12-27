"""Incremental builds with the project's Makefile and a disposable object tree."""

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import data

MAKE = shutil.which('gmake') or 'make'
ASSEMBLY = {'sdk/libcmt/math/acos.asm': 'trans.inc',
            'sdk/libcmt/seh/except_handler3.asm': 'seh.inc',
            'sdk/libcmt/string/strchr.asm': 'string.inc'}
OBJECTS = ('build/obj', 'build/check/obj', 'build/exact/obj', 'build/direct/obj')
SOURCE = 'src/table.c'
ONLINE = ('src/online/live.data.cpp', 'src/online/logon_screen.data.cpp')
# The link command of each build that links
LINKS = {'build': 'tools/direct.py link', 'build/compare': 'tools/link.py build/compare/default.exe',
         'build/check': 'tools/link.py build/check/default.exe'}


class Incremental(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        root = Path(scratch.name)
        for path in [Path('Makefile'), Path('tools/SHA256SUMS'), Path('config/compilers.mk'),
                     *Path('tools').glob('*.py'), *map(Path, ASSEMBLY)]:
            (root / path).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, root / path)
        self.addCleanup(os.chdir, Path.cwd())
        os.chdir(root)
        for source, include in ASSEMBLY.items():
            Path(source).with_name(include).touch()
        Path('src').mkdir()
        Path(SOURCE).write_text('#include "table/a.inc"\n#include "table/b.inc"\n')
        Path('config/splits.txt').write_text('\n'.join([SOURCE, *ASSEMBLY]) + '\n')
        for name in ('data.txt', 'symbols.txt', 'layout.txt', 'xbe.toml', 'stub.txt', 'reals.txt', 'sections.asm'):
            Path('config', name).touch()

        # Only the real placeholder generator runs. Seed the disc-backed
        # includes with the same data and inspect all other recipes with -n.
        self.make('build/stub/gen/src/table.c.ok', dry=False)
        Path('orig').mkdir()
        Path('orig/default.xbe').touch()
        Path('build/compare').mkdir()
        for path in ('build/tools.id', 'build/orig.ok', 'build/driver', 'build/verify.txt', 'build/compare/verify.txt'):
            Path(path).touch()
        for directory in ('build/probe', *OBJECTS):
            prefix = 'build/stub/gen' if directory in ('build/check/obj', 'build/probe') else 'build/gen'
            header = f'{prefix}/src/table/b.inc'
            if directory == 'build/direct/obj':
                # The default build compiles copies of the sources and takes a listing of each.
                Path('build/direct').mkdir(parents=True)
                Path('build/direct/storage.ok').touch()
                for copy in (f'source/{SOURCE}', *(f'source/{source}' for source in ONLINE), 'storage.inc', 'xstring',
                             f'obj/{SOURCE}.obj.cod', *(f'obj/{source.replace(".data", "")}.obj' for source in ONLINE)):
                    Path('build/direct', copy).parent.mkdir(parents=True, exist_ok=True)
                    Path('build/direct', copy).touch()
                for source in ONLINE:
                    Path(f'build/direct/obj/{source}.obj.d').touch()
                    Path(f'build/direct/obj/{source}.obj').touch()
            obj = Path(directory, SOURCE + '.obj')
            obj.parent.mkdir(parents=True, exist_ok=True)
            Path(f'{obj}.d').write_text(f'{obj}: {header}\n{header}:\n')
            obj.touch()
            if directory == 'build/probe':
                data.write(SOURCE, 'build/gen', {'a.inc': '0\n', 'b.inc': '0\n'})
                continue
            for source in ASSEMBLY:
                asm = Path(directory, source + '.obj')
                asm.parent.mkdir(parents=True, exist_ok=True)
                asm.touch()
        Path('build/direct/sections.obj').touch()
        for directory in LINKS:
            for suffix in ('exe', 'map', 'xbe'):
                Path(directory, f'default.{suffix}').touch()
        for stamp in ('build/verify.ok', 'build/compare/verify.ok', 'build/check.ok'):
            Path(stamp).touch()

    def make(self, *args, dry=True, old=('build/tools.id', 'build/orig.ok', 'build/driver')):
        flags = ['-n', *(word for path in old for word in ('-o', path))] if dry else []
        env = {k: v for k, v in os.environ.items() if k not in ('MAKEFLAGS', 'MAKELEVEL', 'MFLAGS')}
        result = subprocess.run([MAKE, *flags, *args], capture_output=True, text=True, env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def test_assembly_includes_rebuild_only_their_callers(self):
        targets = [f'{directory}/{source}.obj' for source in ASSEMBLY for directory in OBJECTS]
        self.assertNotIn('tools/compile.py', self.make(*targets))
        for source, name in ASSEMBLY.items():
            with self.subTest(include=name):
                plan = self.make('-W', str(Path(source).with_name(name)), *targets)
                self.assertEqual(plan.count('tools/compile.py'), len(OBJECTS))
                for directory in OBJECTS:
                    self.assertIn(f'tools/compile.py {directory}/{source}.obj {source}', plan)

    def test_compiler_and_policy_changes_rebuild_every_variant(self):
        targets = [f'{directory}/{SOURCE}.obj' for directory in (*OBJECTS, 'build/probe')]
        self.assertNotIn('tools/compile.py', self.make(*targets))
        for path in ('tools/compile.py', 'tools/wibo.py', 'tools/config.py', 'config/compilers.mk'):
            with self.subTest(path=path):
                plan = self.make('-W', path, *targets)
                for target in targets:
                    self.assertIn(f'tools/compile.py {target} ', plan)

    def test_missing_maps_relink_once_before_image_conversion(self):
        self.assertNotIn('python3 tools/', self.make('all', 'compare', 'check'))
        for directory in LINKS:
            Path(directory, 'default.map').unlink()
        plan = self.make('all', 'compare', 'check')
        for directory, link in LINKS.items():
            self.assertEqual(plan.count(link), 1)
            self.assertLess(plan.index(link), plan.index(f'{directory}/default.map'))
        self.assertNotIn('tools/compile.py', plan)

    def test_missing_include_is_regenerated_before_compile(self):
        for prefix, target in (('build/gen', 'build/obj'), ('build/stub/gen', 'build/check/obj')):
            with self.subTest(prefix=prefix):
                obj = f'{target}/{SOURCE}.obj'
                self.assertNotIn('tools/data.py', self.make(obj))
                Path(prefix, 'src/table/b.inc').unlink()
                plan = self.make(obj)
                self.assertLess(plan.index('tools/data.py'), plan.index(f'tools/compile.py {obj}'))

    def test_tab_indented_include_is_still_generated(self):
        # data.py accepts tabs around the directive. Make has to see the same lines.
        Path(SOURCE).write_text('\t#\tinclude\t"table/a.inc"\n')
        for prefix, target in (('build/gen', 'build/obj'), ('build/stub/gen', 'build/check/obj')):
            with self.subTest(prefix=prefix):
                obj = f'{target}/{SOURCE}.obj'
                plan = self.make(obj)
                self.assertIn('tools/data.py', plan)
                self.assertLess(plan.index('tools/data.py'), plan.index(f'tools/compile.py {obj}'))

    def test_stub_repair_leaves_the_next_build_clean(self):
        include = Path('build/stub/gen/src/table/b.inc')
        expected = include.read_bytes()
        include.unlink()
        self.make('build/stub/gen/src/table.c.ok', dry=False)
        self.assertEqual(include.read_bytes(), expected)
        self.assertNotIn('tools/data.py', self.make('build/stub/gen/src/table.c.ok'))

    def test_toolchain_stamp(self):
        tool = Path('compiler/Bin/cl.exe')
        tool.parent.mkdir(parents=True)
        tool.write_bytes(b'compiler')
        dll = tool.with_suffix('.dll')
        dll.write_bytes(b'library')
        Path('runner').touch()
        stamp = Path('build/tools.id')
        args = ['build/tools.id', 'MSVC=compiler', 'WIBO=runner']
        self.make(*args, dry=False)
        before = stamp.read_bytes()
        self.assertIn(b'compiler/Bin/cl.dll', before)
        os.utime(stamp, (1000, 1000))
        self.make(*args, dry=False)
        self.assertEqual(stamp.stat().st_mtime, 1000)
        dll.unlink()
        self.make('-n', *args, dry=False)
        self.assertEqual(stamp.read_bytes(), before)
        result = subprocess.run([MAKE, *args], capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(stamp.read_bytes(), before)
        self.assertFalse(list(stamp.parent.glob('*.part')))
        dll.write_bytes(b'replacement')
        self.make(*args, dry=False)
        self.assertNotEqual(stamp.read_bytes(), before)

    def test_verifier_module_change_repeats_only_the_comparison(self):
        for goal in ('all', 'compare'):
            with self.subTest(goal=goal):
                plan = self.make('-W', 'tools/listing.py', goal)
                self.assertIn('tools/report.py', plan)
                for command in ('tools/link.py', 'tools/direct.py link', 'tools/compile.py'):
                    self.assertNotIn(command, plan)

    def test_the_default_goal_follows_headers_listings_and_source_copies(self):
        compiled = f'tools/compile.py build/direct/obj/{SOURCE}.obj'
        for goal in ('all', 'build/default.xbe'):
            self.assertIn(compiled, self.make('-W', 'build/gen/src/table/b.inc', goal))
        Path(f'build/direct/obj/{SOURCE}.obj.cod').unlink()
        self.assertIn(compiled, self.make('all'))
        Path(f'build/direct/obj/{SOURCE}.obj.cod').touch()
        self.assertNotIn('tools/segments.py', self.make('all'))
        Path('build/direct/source', SOURCE).unlink()
        self.assertIn('tools/segments.py build/direct', self.make('all'))

    def test_record_and_progress_read_the_compare_build(self):
        self.assertIn('tools/record.py --write build/check/default.exe build/check/default.map build/compare/verify.txt',
                      self.make('record'))
        self.assertIn('tools/progress.py build/compare/default.exe build/compare/default.map build/compare/verify.txt',
                      self.make('progress'))
        Path('build/compare/verify.ok').unlink()
        for goal in ('record', 'progress'):
            with self.subTest(goal=goal):
                self.assertIn('tools/report.py build/compare/verify.txt', self.make(goal))

    def test_every_goal_that_reads_the_game_asks_for_it_first(self):
        Path('orig/default.xbe').unlink()
        for goal in ('all', 'compare', 'exact', 'placements', 'record', 'progress'):
            with self.subTest(goal=goal):
                result = subprocess.run([MAKE, '-n', goal], capture_output=True, text=True)
                self.assertEqual(result.returncode, 2)
                self.assertIn('Missing orig/default.xbe', result.stderr)
        self.make('check')

    def test_only_the_makefiles_goals_are_goals(self):
        # The default build keeps its objects in build/direct. That must not make direct a goal.
        for goal in ('direct', 'default'):
            with self.subTest(goal=goal):
                result = subprocess.run([MAKE, '-n', goal], capture_output=True, text=True)
                self.assertEqual(result.returncode, 2)
                self.assertIn(f"No rule to make target '{goal}'", result.stderr)

    def test_another_links_files_under_the_same_names_are_replaced(self):
        # A tree without the driver stamp can hold a link with free addresses as
        # build/default.exe, with every file newer than its inputs.
        # Leave out the section object, which follows the stamp as well.
        old = ('build/tools.id', 'build/orig.ok', 'build/direct/sections.obj', 'FORCE')
        self.make('build/driver', dry=False)
        os.utime('build/driver', (1000, 1000))
        self.make('build/driver', dry=False)
        self.assertNotIn('python3 tools/', self.make('all', old=old))
        Path('build/driver').unlink()
        self.make('build/driver', dry=False)
        plan = self.make('all', old=old)
        self.assertEqual(plan.count('tools/direct.py link'), 1)
        self.assertNotIn('tools/compile.py', plan)

    def test_a_changed_driver_repeats_the_check_without_a_new_link(self):
        # direct.py check reads build/driver. A link that left the earlier
        # files must not leave the earlier verdict with them.
        plan = self.make('all', old=('build/tools.id', 'build/orig.ok', 'build/default.exe', 'build/default.map'))
        self.assertNotIn('tools/direct.py link', plan)
        self.assertIn('--then tools/direct.py check', plan)

    def test_only_the_command_line_selects_the_wine_link(self):
        with mock.patch.dict(os.environ, WINE='wine'):
            self.assertIn("'wibo tools/wibo'", self.make('build/driver', old=()))
        self.assertIn("'wine wine'", self.make('WINE=wine', 'build/driver', old=()))

    def test_the_file_check_comes_before_the_report(self):
        # report.py runs the command after --then before it writes verify.txt.
        check = 'tools/direct.py check'
        recipe = [line for line in self.make('-pn', 'help').split('\nbuild/verify.ok:')[1].split('\n\n')[0].splitlines()
                  if check in line]
        self.assertEqual(len(recipe), 1)
        self.assertTrue(recipe[0].endswith(f'build/probe --then {check}'), recipe[0])

    def test_wine_link_reads_the_pdb_path_from_image_settings(self):
        flags = ['WINE=wine']
        target = Path('build/default.exe')
        self.assertNotIn('tools/direct.py', self.make(*flags, target))
        for changed in ('config/xbe.toml', 'config/layout.txt', 'tools/linkdata.py', 'tools/imagebld.py'):
            with self.subTest(changed=changed):
                self.assertIn('tools/direct.py link', self.make(*flags, '-W', changed, target))


if __name__ == '__main__':
    unittest.main()
