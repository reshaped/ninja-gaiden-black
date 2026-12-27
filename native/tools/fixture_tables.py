"""Generate the Xbox toolchain's placeholder includes for synthetic fixtures only."""

from collections import defaultdict
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from config import macros
from data import INCLUDE, stub, write


def arm_literals(files, rows):
    """Keep Xbox UTF-16 literals separate from Darwin's 32-bit wide CRT."""
    names = {row.name for row in rows if row.kind == "wide"}
    if names:
        lines = files["text.inc"].splitlines(keepends=True)
        for index, line in enumerate(lines):
            if line.split()[1] in names:
                name, body = line.split(' L"', 1)
                lines[index] = name + re.sub(r'L("(?:[^"\\]|\\.)*")', r"u\1", ' L"' + body)
        files["text.inc"] = "".join(lines)
    return files


# The placeholders have no conversions, and one name for each macro. The save
# list needs more. It reads a slot back from the number that starts a save's
# name, and it finds its saves and the other title's on one drive, which
# platform/profile.cpp calls U:. The name formats here are invented.
SAVE_DRIVE = r'"U:\\"'
TEXTS = {
    "src/save/save_list.cpp": {
        "MISSION_NAME_FORMAT_TEXT": 'u"%d. %s"',
        "CHAPTER_NAME_FORMAT_TEXT": 'u"%d. %d %s"',
        "SAVES_FIND_ROOT_TEXT": SAVE_DRIVE,
        "OTHER_TITLE_ROOT_TEXT": SAVE_DRIVE,
    },
    "src/save/save_file.cpp": {"SAVES_ROOT_TEXT": SAVE_DRIVE},
    "src/menu/save_texts.cpp": {"PLAY_TIME_WIDE_FORMAT_TEXT": 'u"%d:%d"'},
}


def replace_texts(files, texts):
    lines = files["text.inc"].splitlines(keepends=True)
    for name, text in texts.items():
        found = [i for i, line in enumerate(lines) if line.split()[1] == name]
        if len(found) != 1:
            raise SystemExit(f"Expected one placeholder for {name}")
        lines[found[0]] = f"#define {name} {text}\n"
    files["text.inc"] = "".join(lines)


def generate(directory, sources):
    if unread := TEXTS.keys() - set(sources):
        raise SystemExit(f"Texts for sources that are not built: {sorted(unread)}")
    rows = defaultdict(list)
    for macro in macros():
        rows[macro.source].append(macro)
    for source in sources:
        text = Path(source).read_text("latin-1")
        if INCLUDE.search(text):
            files = stub(source, text, rows[source])
            files = arm_literals(files, rows[source])
            if source in TEXTS:
                replace_texts(files, TEXTS[source])
            write(source, directory, files)
    (directory / "tables.stamp").touch()


if __name__ == "__main__":
    generate(Path(sys.argv[1]), Path(sys.argv[2]).read_text().splitlines())
