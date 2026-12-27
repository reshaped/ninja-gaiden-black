"""Run Visual C++ 7.1, MASM or LIB under wibo.

    python3 tools/compile.py OBJECT SOURCE [OPTION...]

Convert /showIncludes output into a Make dependency file. Touch the object
last so its new .d file doesn't trigger a rebuild.
"""

import os
import re
import sys
from pathlib import Path

from config import fail, save, warnings
from wibo import local, program, run

INCLUDED = 'Note: including file:'
# MSVC diagnostics can name either a file or the command line.
WARNING = re.compile(r'(?:(.+?)\([0-9]+\) : |\w+ : (?:Command line )?)warning ([A-Z][0-9]+)')
DEFINITION = re.compile(r"\s+.+?\(\d+\) : definition of '.+' (?:used|ignored)")


def unlisted(said, source):
    """Check warnings against the file that triggered them. Generated includes
    and compiler headers inherit the source file's policy."""
    for line in said:
        found = WARNING.match(line)
        named = local(found[1]) if found and found[1] else source
        if found and found[2] not in warnings(named if named.startswith(('src/', 'sdk/')) else source):
            yield line


def diagnostics(lines):
    """Suppress accepted warnings and the two definition notes after C4288."""
    remaining = 0
    for line in lines:
        warning = WARNING.match(line)
        if warning:
            remaining = 2 if warning[2] == 'C4288' else 0
        elif remaining and DEFINITION.fullmatch(line):
            remaining -= 1
        else:
            remaining = 0
            yield line


def main():
    if len(sys.argv) < 3:
        fail(__doc__.split('\n\n')[1].strip())
    target, source, options = sys.argv[1], sys.argv[2], sys.argv[3:]
    scratch = f'{target}.tmp'
    Path(target).parent.mkdir(parents=True, exist_ok=True)
    if source.endswith('.def'):
        status, text = run([program('lib.exe'), '/nologo', '/machine:x86', f'/def:{source}', f'/out:{target}'], scratch)
        # LIB leaves an unused export file beside the import library.
        Path(target).with_suffix('.exp').unlink(missing_ok=True)
        said = [line for line in text.splitlines() if line.strip() and 'Creating library' not in line]
    elif source.endswith('.asm'):
        status, text = run([program('ml.exe'), '/nologo', '/c', '/coff', *options, f'/Fo{target}', source], scratch)
        said = [line for line in text.splitlines() if line.strip() and not line.startswith(' Assembling:')]
    else:
        status, text = run([program('cl.exe'), '/nologo', '/c', '/showIncludes', *options, f'/Fo{target}', source], scratch)
        headers, said = [], []
        for line in text.splitlines():
            if line.startswith(INCLUDED):
                headers.append(local(line[len(INCLUDED):]))
            elif line.strip() and line.strip() != Path(source).name:
                said.append(line)
        headers = list(dict.fromkeys(headers))
        if not status:
            save(f'{target}.d', ''.join([f'{target}: {source} ' + ' '.join(headers) + '\n'] + [f'{h}:\n' for h in headers]).encode())
    warned = list(unlisted(said, source))
    if status or warned:
        Path(target).unlink(missing_ok=True)
        fail(*said, f'{source}: exit {status}' if status else f'{source}: unexpected warning (see config/compilers.mk)')
    os.utime(target)
    verbose = os.environ.get('V') not in (None, '', '0')
    for line in said if verbose else diagnostics(said):
        print(line)


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(130)
