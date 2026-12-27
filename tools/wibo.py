"""Run the Visual C++ tools under wibo.

Retry a timeout or fatal signal up to twice. Return the tool's exit status
on a normal exit, including errors. Set HUNG=0 to disable the timeout.
"""

import os
import shutil
import signal
import subprocess
from pathlib import Path

from config import fail

TRIES = 3


def program(name):
    return str(Path(os.environ.get('MSVC', 'tools/msvc71')) / 'Bin' / name)


def local(path):
    """Restore the on-disk spelling of a Windows path. Keep project paths relative."""
    path = path.strip().replace('\\', '/')
    path = Path(path[2:] if path[1:2] == ':' else path).absolute()
    root = Path.cwd()
    spelled = root if path.is_relative_to(root) else Path(path.anchor)
    for part in path.relative_to(spelled).parts:
        # MSVC lowercases some diagnostics. An existence check can't recover
        # the original case on a case-insensitive volume.
        try:
            names = os.listdir(spelled)
        except OSError:
            names = ()
        if part not in names:
            part = next((name for name in names if name.lower() == part.lower()), part)
        spelled /= part
    return str(spelled.relative_to(root) if spelled.is_relative_to(root) else spelled)


def stopped(number, frame):
    """Use the Ctrl-C cleanup path for TERM and HUP."""
    raise KeyboardInterrupt


def run(arguments, scratch):
    """Recreate scratch for each attempt. Return the exit status and combined output."""
    wibo = os.environ.get('WIBO', 'tools/wibo')
    hung = float(os.environ.get('HUNG', '600')) or None
    environment = dict(os.environ, TMPDIR=str(Path(scratch).resolve()), TMP=str(Path(scratch).resolve()))
    signal.signal(signal.SIGTERM, stopped)
    signal.signal(signal.SIGHUP, stopped)
    for attempt in range(1, TRIES + 1):
        shutil.rmtree(scratch, ignore_errors=True)
        Path(scratch).mkdir(parents=True)
        process = subprocess.Popen([wibo, *arguments], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   env=environment, start_new_session=True)
        try:
            printed, _ = process.communicate(timeout=hung)
            status = process.returncode
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            printed, _ = process.communicate()
            status = None
        except BaseException:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()
            shutil.rmtree(scratch, ignore_errors=True)
            raise
        shutil.rmtree(scratch, ignore_errors=True)
        text = printed.decode('latin-1')
        if status is not None and status >= 0:
            return status, text
        said = f'ran past {hung:.0f} seconds' if status is None else f'was killed by signal {-status}'
        if attempt == TRIES:
            fail(text, f'{Path(arguments[0]).name} under wibo {said} {TRIES} times')
        print(f'{Path(arguments[0]).name} under wibo {said}; running it again', flush=True)
