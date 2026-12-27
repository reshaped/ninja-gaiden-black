"""Rebuild the startup descriptors, from the repository root.

python3 native/tools/layout.py --probes build/probe > native/content/layout.h
python3 native/tools/layout.py --clang clang++ --check native/content/layout.h
python3 native/tools/layout.py --check-inputs native/content/layout.h

The first form takes matching /GL- /Z7 objects. The second independently
checks the layouts using Clang's i686 Windows target and placeholder data.
The last command verifies the inputs to the checked-in layout without
installing a compiler. None of these commands opens an Xbox executable.
"""
import argparse
import bisect
import hashlib
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
import codeview
import config
import data
from image import spelled

# name, count, layout of one element. every element is read field by
# field. these shapes are a check against the actual CodeView records
BODIES = {
    'src/file/loaded.cpp': {'load_step_files': (7, '4*s4')},
    'src/scene/list.cpp': {'scene_lists': (140, 'p4')},
    'src/scene/scene.cpp': {'scene_command_sizes': (111, 'code:u2 size:u2')},
    'src/text/texts.cpp': {},
}
TEXTS = {
    'src/file/archive.cpp': 'ARCHIVE_FILE_FORMAT_TEXT',
    'src/file/loaded.cpp': 'DIRECTORY_NAME_TEXT',
    'src/movie/play.cpp': ' '.join(f'MOVIE_{i}_NAME_TEXT' for i in range(40)),
}


def probe(clang, root, source, text, rows):
    target = root / (source + '.obj')
    if clang:
        data.write(source, root, data.stub(source, text, rows))
        subprocess.run([clang, '-target', 'i686-pc-windows-msvc', '-g', '-gcodeview',
                        '-std=c++14', '-fms-extensions', '-fno-rtti', '-fdelayed-template-parsing',
                        '-Wno-ignored-attributes', '-Wno-missing-braces',
                        '-Wno-pointer-bool-conversion', '-Wno-format-extra-args',
                        '-Isrc', '-Isdk', '-Isdk/include', '-Itools/msvc71/Include',
                        '-I' + str(root / 'src'), '-c', source, '-o', str(target)], check=True)
    return codeview.Debug(target)


def shape(kind):
    if isinstance(kind, codeview.Array):
        return f'{kind.size // kind.element.size}*{shape(kind.element)}'
    if isinstance(kind, codeview.Scalar):
        return f'{kind.kind[0]}{kind.size}'
    parts, at = [], 0
    for field in kind.members:
        if field.offset > at:
            parts.append(f'+{field.offset - at}')
        if field.offset < at or field.width or kind.union:
            config.fail(f'{kind.spelled}.{field.name}: unsupported field layout')
        parts.append(field.name + ':' + shape(field.type))
        at = field.offset + field.type.size
    if at < kind.size:
        parts.append(f'+{kind.size - at}')
    elif at != kind.size:
        config.fail(f'{kind.spelled}: unexpected trailing padding')
    return ' '.join(parts)


def sources():
    return sorted(set(BODIES) | set(TEXTS))


def fingerprint():
    inputs = hashlib.sha256()
    for path in ['config/layout.txt', 'config/data.txt', 'config/symbols.txt',
                 'SHA256SUMS', *sources()]:
        inputs.update(Path(path).read_bytes())
    exporter = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    return f'// exporter {exporter}\n// inputs {inputs.hexdigest()}'


def generate(args, root):
    table = config.symbols()
    placed = {s.name: s.address for s in table}
    starts = sorted(set(placed.values()))
    code = config.code_ranges()
    rows = config.macros()

    sections = {r[1]: (int(r[2], 16), int(r[3], 16))
                for _, r, _ in config.rows('config/layout.txt')
                if r[0] == 'section' and r[1] in ('.rdata', '.data')}

    def field(name, addr, count, stride, section=None, member=False):
        end = addr + count * stride
        matches = [name for name, (lo, hi) in sections.items() if lo <= addr < end <= hi]
        if len(matches) != 1 or (section and matches[0] != section):
            config.fail(f'{name} outside expected data section')
        section = matches[0]
        limit = min(starts[bisect.bisect_right(starts, addr)], sections[section][1])
        if end > limit or any(addr < b and end > a for a, b in code):
            config.fail(f'{name} crosses a symbol or code boundary')
        values = f'"{name}", "{section}", {addr:#010x}, {limit:#010x}, {count}, {stride}'
        if member:
            return f'    {{{values}}},'
        return f'inline constexpr Field {name}{{\n    {values}}};'

    lines = []
    for source in sources():
        text = Path(source).read_text('latin1')
        bodies, macros = data.included(source, text)
        own = {row.name: row for row in rows if row.source == source}
        lines.append('\n// ' + source)
        movies = source == 'src/movie/play.cpp'
        if movies:
            lines.append('inline constexpr Field movie_names[] = {')
        for name in TEXTS.get(source, '').split():
            row = own[name]
            if row.kind != 'text' or 'text' not in macros:
                config.fail(f'{source}: missing {name}')
            lines.append(field(name.lower(), row.address, row.length + 1, 1, '.rdata',
                               member=movies))
        if movies:
            lines.append('};')
        if source not in BODIES:
            continue
        debug = probe(args.clang, root, source, text, own.values())
        variables = {}
        for symbol, variable in debug.variables.items():
            address = placed.get(symbol, placed.get(spelled(symbol)))
            if variable.defined and address is not None:
                variables.setdefault(variable.name, []).append((address, variable.type))

        def lookup(name):
            if len(variables.get(name, [])) != 1:
                config.fail(f'{source}: need exactly one {name}')
            [(address, type_id)] = variables[name]
            return address, debug.type(type_id)

        if source == 'src/text/texts.cpp':
            name = 'program_texts_7'
            addr, kind = lookup(name)
            if shape(kind) != '5*id:u4 texts:2*p4':
                config.fail(f'{source}: {name} has unexpected shape {shape(kind)}')
            lines.append(field(name, addr, 5, kind.element.size))
        if source == 'src/scene/list.cpp':
            lines.append('inline constexpr Field scene_entries[] = {')
            for name in sorted(b for b in bodies if re.fullmatch(r'scene_\d+_list', b)):
                addr, kind = lookup(name)
                if shape(kind.element) != 'kind:u2 value:u2 number:u1 pad_5:c1':
                    config.fail(f'{source}: {name} has unexpected shape {shape(kind)}')
                lines.append(field(name, addr, kind.size // kind.element.size, kind.element.size,
                                   member=True))
            lines.append('};')
        for name, (count, wanted) in sorted(BODIES.get(source, {}).items()):
            addr, kind = lookup(name)
            if name not in bodies or shape(kind) != f'{count}*{wanted}':
                config.fail(f'{source}: {name} has unexpected shape {shape(kind)}')
            lines.append(field(name, addr, kind.size // kind.element.size, kind.element.size))
    return f'''// generated by native/tools/layout.py from placeholder CodeView probes
{fingerprint()}
#pragma once

#include "content/xbe.h"

namespace ngb::content::layout {{

struct Field {{
    const char *name;
    const char *section;
    std::uint32_t address;
    std::uint32_t limit;
    std::uint32_t count;
    std::uint32_t stride;
}};

inline constexpr char sha256[] =
    "{Path('SHA256SUMS').read_text().split()[0]}";
''' + '\n'.join(lines) + '\n\n}\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--clang')
    source.add_argument('--probes', type=Path)
    source.add_argument('--check-inputs', type=Path)
    parser.add_argument('--check', type=Path)
    args = parser.parse_args()
    if args.check_inputs:
        if args.check:
            parser.error('--check requires --clang or --probes')
        if args.check_inputs.read_text().splitlines()[1:3] != fingerprint().splitlines():
            config.fail(f'{args.check_inputs}: stale layout inputs. Regenerate with native/tools/layout.py')
        return
    with tempfile.TemporaryDirectory() as tmp:
        output = generate(args, args.probes or Path(tmp))
    if args.check:
        if args.check.read_bytes() != output.encode():
            config.fail(f'{args.check}: stale startup layout')
    else:
        print(output, end='')


if __name__ == '__main__':
    main()
