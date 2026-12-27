"""Check a verifier report before accepting a build or updating its baseline.

report.py REPORT VERIFIER-ARGUMENTS... [--then TOOL ARGUMENTS...]
"""

import re
import subprocess
import sys
from pathlib import Path

from config import fail, hexa, save, symbols


INSERTS = ('$$XTIMAGE', '$$XSIMAGE', '.XTLID')


def validate(text, rows, inserts=INSERTS):
    """Require a successful verdict for every named symbol and inserted section."""
    lines = text.splitlines()
    if len(lines) < 2 or lines[-1] != f'{len(lines) - 1} of {len(lines) - 1} match':
        fail('incomplete or unsuccessful verification report')
    expected = {f'{row.name} at {hexa(row.address)}' for row in rows}
    if not expected:
        fail('no symbols to verify')
    named = set()
    sections = set(inserts)
    for number, line in enumerate(lines[:-1], 1):
        if not line.startswith('MATCH  '):
            fail(f'line {number}: expected MATCH')
        subject = line[7:]
        if number <= len(expected):
            if subject not in expected or subject in named:
                fail(f'line {number}: unexpected or repeated symbol {subject}')
            named.add(subject)
        elif subject in sections:
            sections.remove(subject)
        elif subject in expected or not re.fullmatch(r'.+ at 0x[0-9a-f]{8}', subject):
            fail(f'line {number}: unexpected verdict {subject}')
    if named != expected:
        fail(f'missing verdict for {min(expected - named)}')
    if sections:
        fail(f'missing verdict for {min(sections)}')
    return lines[-1]


def checked(path, rows):
    """Read the report for the North American release."""
    return validate(Path(path).read_text(), rows)


def run(path, command, then=()):
    """Keep failed comparisons separate from the last successful report. The
    command in then, which compares the files, has to succeed as well."""
    result = subprocess.run(command, stdout=subprocess.PIPE)
    try:
        if result.returncode:
            lines = result.stdout.splitlines()
            failures = [line for line in lines if line.startswith((b'DIFFER ', b'ABSENT '))]
            matched = sum(line.startswith(b'MATCH  ') for line in lines)
            total = matched + len(failures)
            if result.returncode == 1 and failures and len(lines) == total + 1 and \
                    lines[-1] == f'{matched} of {total} match'.encode():
                fail(*[line.decode(errors='replace') for line in failures[:20]], lines[-1].decode())
            for line in [s for s in lines if not s.startswith(b'MATCH  ')][:20]:
                print(line.decode(errors='replace'), file=sys.stderr)
            fail(f'verifier exited with status {result.returncode}')
        rows = symbols()
        if '--direct' in command:
            from segments import with_aliases
            rows = with_aliases(rows)
        summary = validate(result.stdout.decode(), rows)
        if then and subprocess.run(then).returncode:
            fail(f'every name matches, but {" ".join(then[1:])} failed')
    except (SystemExit, UnicodeError):
        failed = path.with_suffix('.failed.txt')
        save(failed, result.stdout)
        print(f'verifier output saved in {failed}', file=sys.stderr)
        raise
    save(path, result.stdout)
    print(summary)


if __name__ == '__main__':
    path, *arguments = sys.argv[1:]
    at = arguments.index('--then') if '--then' in arguments else len(arguments)
    then = [sys.executable, *arguments[at + 1:]] if arguments[at:] else []
    run(Path(path), [sys.executable, 'tools/verify.py', *arguments[:at]], then)
