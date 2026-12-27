"""Install a verified copy of the North American executable in orig/."""

import hashlib
import os
import re
import shutil
from pathlib import Path
from tempfile import NamedTemporaryFile

from config import fail

DESTINATION = Path('orig/default.xbe')


def release_hash():
    matches = [line.split() for line in Path('SHA256SUMS').read_text().splitlines()
               if line.split()[-1:] == [str(DESTINATION)]]
    if len(matches) != 1 or len(matches[0]) != 2 or not re.fullmatch('[0-9a-f]{64}', matches[0][0]):
        fail(f'SHA256SUMS: expected one SHA-256 for {DESTINATION}')
    return matches[0][0]


def released(data, source):
    """Require the bytes of the North American executable before comparing
    anything with them. Make checks orig/ only when the file is newer than its
    stamp, and a check run by hand not at all."""
    if hashlib.sha256(data).hexdigest() != release_hash():
        fail(f'{source}: expected default.xbe from the North American disc')


def verify(stream, digest, source):
    if hashlib.file_digest(stream, 'sha256').hexdigest() != digest:
        fail(f'{source}: expected default.xbe from the North American disc')


def install(source):
    digest = release_hash()
    with source.open('rb') as original:
        if DESTINATION.exists() and os.path.samestat(os.fstat(original.fileno()), DESTINATION.stat()):
            verify(original, digest, source)
            return
        DESTINATION.parent.mkdir(exist_ok=True)
        with NamedTemporaryFile(dir=DESTINATION.parent, delete=False) as staged:
            path = Path(staged.name)
            try:
                shutil.copyfileobj(original, staged)
                staged.close()
                with path.open('rb') as copy:
                    verify(copy, digest, source)
                path.replace(DESTINATION)
            finally:
                path.unlink(missing_ok=True)


if __name__ == '__main__':
    try:
        install(Path(os.environ['XBE']))
    except OSError as error:
        fail(str(error))
