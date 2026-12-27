"""Failure cases for verification reports and input extents."""

import io
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import report
import segments
from config import Range, Symbol
from test_verify import Proof, game

ROWS = [Symbol(0x11000, 'f', ''), Symbol(0x11020, 'g', '')]
F, G = 'MATCH  f at 0x00011000', 'MATCH  g at 0x00011020'
INSERTS = ['MATCH  ' + name for name in report.INSERTS]


def complete(*lines):
    return '\n'.join([*lines, f'{len(lines)} of {len(lines)} match', ''])


class Report(unittest.TestCase):
    @patch('sys.stdout', new=io.StringIO())
    @patch('sys.stderr', new=io.StringIO())
    @patch('report.symbols', return_value=[Symbol(0x222b20, segments.ASSIGN, '')])
    def test_only_direct_requires_the_extra_assign_alias(self, _):
        name = f'MATCH  {segments.ASSIGN} at 0x00222b20'
        alias = f'MATCH  {segments.ASSIGN_COPY} at 0x00222b20'
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'verify.txt'
            command = [sys.executable, '-c', f'print({complete(name, *INSERTS)!r}, end="")']
            report.run(path, command)
            with self.assertRaises(SystemExit):
                report.run(path, [*command, '--direct'])
            text = complete(name, alias, *INSERTS)
            report.run(path, [sys.executable, '-c', f'print({text!r}, end="")', '--direct'])
            self.assertEqual(path.read_text(), text)

    def test_named_symbols_and_inserted_sections(self):
        self.assertEqual(report.validate(complete(G, F, *INSERTS), ROWS), '5 of 5 match')
        for text in ('', '0 of 0 match', '2 of 2 match', complete(F, *INSERTS), complete(F, F, *INSERTS),
                     complete(F, G, F, *INSERTS), complete(F, G), complete(F, G, 'DIFFER unknown', *INSERTS),
                     complete(F, G, *INSERTS).replace('5 of 5', '4 of 4'), F + '\n' + G):
            with self.subTest(text=text), self.assertRaises(SystemExit):
                report.validate(text, ROWS)

    @patch('sys.stdout', new=io.StringIO())
    @patch('sys.stderr', new=io.StringIO())
    @patch('report.symbols', return_value=ROWS)
    def test_a_failed_process_cannot_install_a_passing_report(self, _):
        text = complete(F, G, *INSERTS)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'verify.txt'
            command = [sys.executable, '-c', f'print({text!r}, end="")']
            report.run(path, command)
            self.assertEqual(path.read_text(), text)
            path.unlink()
            with self.assertRaises(SystemExit):
                report.run(path, [*command[:-1], command[-1] + '; exit(1)'])
            self.assertFalse(path.exists())
            self.assertEqual(path.with_suffix('.failed.txt').read_text(), text)

    @patch('sys.stdout', new=io.StringIO())
    @patch('sys.stderr', new=io.StringIO())
    @patch('report.symbols', return_value=ROWS)
    def test_a_failed_file_check_cannot_install_a_passing_report(self, _):
        text = complete(F, G, *INSERTS)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'verify.txt'
            command = [sys.executable, '-c', f'print({text!r}, end="")']
            with self.assertRaisesRegex(SystemExit, 'every name matches, but -c .* failed'):
                report.run(path, command, [sys.executable, '-c', 'exit(1)'])
            self.assertFalse(path.exists())
            self.assertEqual(path.with_suffix('.failed.txt').read_text(), text)
            # The report must not stand while the file check runs either.
            report.run(path, command, [sys.executable, '-c', f'import os; exit(os.path.exists({str(path)!r}))'])
            self.assertEqual(path.read_text(), text)

    @patch('sys.stderr', new=io.StringIO())
    def test_mismatch_preserves_previous_report(self):
        text = 'DIFFER f at 0x00011000: first byte\n0 of 1 match\n'
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'verify.txt'
            previous = complete(F, G, *INSERTS)
            path.write_text(previous)
            with self.assertRaisesRegex(SystemExit, 'DIFFER f'):
                report.run(path, [sys.executable, '-c', f'print({text!r}, end=""); exit(1)'])
            self.assertEqual(path.read_text(), previous)
            self.assertEqual(path.with_suffix('.failed.txt').read_text(), text)

    def test_full_source_range_in_section(self):
        proof = Proof.__new__(Proof)
        proof.game = game()
        for end in (0x11000, 0x11100, 0x11101, 0x13000):
            proof.split = {'test.cpp': [Range('.text', 0x11000, end)]}
            self.assertEqual(bool(proof.ranges()), end != 0x11100)
