"""Link the Xbox executable and write its map.

    python3 tools/link.py IMAGE OBJECT...

The caller supplies the objects in link order. Pass them to link.exe in that
order, followed by the import libraries. LINK generates code at link time (/LTCG) and
writes the listings requested with /FAc. The entry point is mainCRTStartup from
XAPI. LINK removes unused code, folds identical functions and keeps relocations
so imagebld.py can rebase the image.

LINK writes IMAGE and a map beside it with the filename suffix replaced by .map.
A link that leaves either file unwritten fails.
The map lists public and static symbols. /MAPINFO:FIXUPS adds the fields that
verify.py follows to check references. Set SOURCE_DATE_EPOCH to zero so wibo
gives LINK the same timestamp on every run.

Warnings fail the link unless config/compilers.mk allows them for the named file
or the source that produced the named object.

LINK holds one file open per object. Raise the open-file limit to the system
maximum and stop before linking if that leaves too few descriptors.
"""

import re
import resource
import os
import sys
from pathlib import Path

from config import fail, warnings
from wibo import local, program, run

OPTIONS = ['/nologo', '/LTCG', '/NODEFAULTLIB', '/SUBSYSTEM:XBOX', '/ENTRY:mainCRTStartup', '/OPT:REF', '/OPT:ICF',
           '/MAPINFO:FIXUPS']
# Suppress routine progress messages from /LTCG.
QUIET = ('Generating code', 'Finished generating code')
# A warning code follows a source path with an optional line number or an object path.
WARNING = re.compile(r'(.+?)(?:\([0-9]+\))? : warning ([A-Z]+[0-9]+)')
# Reserve this many descriptors in addition to one per object.
SPARE = 256


def source_of(named):
    """Resolve a warning path to a local file. If LINK names an object or
    library, return the corresponding source path. For example,
    build/obj/src/a.cpp.obj maps to src/a.cpp.
    """
    path = local(named)
    found = re.fullmatch(r'build/(?:(?:check|exact|direct)/)?(?:obj|ordered)/(.+)\.(?:obj|lib)', path)
    return found[1] if found else path


def main():
    if len(sys.argv) < 3:
        fail(__doc__.split('\n\n')[1].strip())
    link(Path(sys.argv[1]), sys.argv[2:])


def link(image, objects, extra=()):
    """Link the objects, libraries last, with the extra options."""
    objects = list(map(str, objects))
    _, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
    needed = len(objects) + SPARE
    if hard != resource.RLIM_INFINITY and hard < needed:
        fail(f'the link holds {needed} files open, and this system allows {hard}: raise the hard limit, ulimit -Hn')
    resource.setrlimit(resource.RLIMIT_NOFILE, (hard, hard))
    image.parent.mkdir(parents=True, exist_ok=True)
    listed = image.with_suffix('.rsp')
    ordered = [o for o in objects if not o.endswith('.lib')] + [o for o in objects if o.endswith('.lib')]
    options = [*OPTIONS, *extra, f'/MAP:{image.with_suffix(".map")}', f'/OUT:{image}']
    listed.write_text(''.join(f'{o}\n' for o in ordered))
    os.environ['SOURCE_DATE_EPOCH'] = '0'
    # The files of an earlier link must not pass for this one's.
    written = (image, image.with_suffix('.map'))
    for path in written:
        path.unlink(missing_ok=True)
    status, text = run([program('link.exe'), *options, f'@{listed}'], f'{image}.tmp')
    said = [line for line in text.splitlines() if line.strip() and not line.startswith(QUIET)]
    warned = [line for line in said if (found := WARNING.match(line)) and found[2] not in warnings(source_of(found[1]))]
    if status or warned:
        image.unlink(missing_ok=True)
        fail(*said, f'link.exe: exit {status}' if status else 'link.exe: a warning config/compilers.mk doesn\'t list')
    if missing := [str(path) for path in written if not path.is_file()]:
        fail(*said, f'link.exe: exit 0 without writing {" or ".join(missing)}')
    for line in said:
        if not WARNING.match(line):
            print(line)


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        # wibo.py has already stopped the child. Return the usual Ctrl-C status.
        sys.exit(130)
