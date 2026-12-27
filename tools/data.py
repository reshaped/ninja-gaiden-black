"""Generate initializer files for one source file.

    python3 tools/data.py --stub SOURCE DIRECTORY
    python3 tools/data.py SOURCE DIRECTORY PROBE GAME
    python3 tools/data.py SOURCE.asm DIRECTORY GAME

For src/ai/decision.cpp, the compiler searches DIRECTORY/src. The include
directory mirrors the source path and each .inc file takes its name from the
variable.

    unsigned char decision_command_lengths[DECISION_COMMANDS] = {
    #include "ai/decision/decision_command_lengths.inc"
    };

symbols.txt supplies the addresses. The probe, compiled with /GL- and /Z7,
supplies types and sizes. Each read must stay within the variable's section,
clear of instructions and the next symbol. Pointers must resolve to names.
Nonzero padding, nonfinite floats and invalid booleans fail the build.

data.txt lists the macros for text.inc and values.inc. Assembly has no
probe. Its text.inc defines public, NUL-terminated strings and values.inc
defines MASM macros that emit four-byte words with dd.

The stub build uses zeros and distinct placeholder strings so the compiler
preserves the size and identity of each string within a source file.
"""

import bisect
import re
import struct
import sys
from pathlib import Path

import codeview
from codeview import Array, Scalar
from config import code_ranges, fail, macros, save, symbols
from image import spelled
from xbe import INSERTED, Xbe

INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*"([^"]+)/([A-Za-z0-9_]+)\.inc"', re.M)
ASSEMBLY_INCLUDE = re.compile(r'^[ \t]*include[ \t]+([^ \t;\n]+)/([A-Za-z0-9_]+)\.inc[ \t]*(?:;|$)', re.M | re.I)
# Array elements per output line, indexed by element width in bytes.
PER_LINE = {1: 16, 2: 8, 4: 8, 8: 4}


def stem(source):
    """Drop the source root and file extension to get the include directory."""
    return str(Path(*Path(source).parts[1:]).with_suffix(''))


def included(source, text):
    """Return the initializer names and macro files included by this source."""
    bodies, kinds = [], set()
    assembly = source.endswith('.asm')
    for directory, name in (ASSEMBLY_INCLUDE if assembly else INCLUDE).findall(text):
        if directory != stem(source):
            fail(f'{source}: it includes "{directory}/{name}.inc", and its own files are under "{stem(source)}/"')
        if name in ('text', 'values'):
            kinds.add(name)
        elif assembly:
            fail(f'{source}: it includes "{directory}/{name}.inc", and an assembly source has no types to write a body by')
        else:
            bodies.append(name)
    return bodies, kinds


def quoted(data):
    """Quote a C string. Three octal digits keep a following digit separate.
    Escape question marks to prevent trigraphs."""
    out = []
    for byte in data:
        if 32 <= byte < 127 and byte not in b'"\\?':
            out.append(chr(byte))
        elif byte in b'"\\':
            out.append('\\' + chr(byte))
        else:
            out.append(f'\\{byte:03o}')
    return '"' + ''.join(out) + '"'


def wide_quoted(data):
    """Quote a wide C string. A hex escape consumes all following hex
    digits, so split the literal before a digit that would join the escape."""
    out, escaped = [], False
    for unit, in struct.iter_unpack('<H', data):
        character = chr(unit)
        if 32 <= unit < 127 and character not in '"\\?':
            if escaped and character in '0123456789abcdefABCDEF':
                out.append('" L"')
            out.append(character)
        elif character in '"\\':
            out.append('\\' + character)
        elif unit < 0o1000:
            out.append(f'\\{unit:03o}')
        else:
            out.append(f'\\x{unit:04x}')
        escaped = unit >= 0o1000
    return 'L"' + ''.join(out) + '"'


def placeholder(index, length, wide):
    """Encode the index in base 254. Reserve NUL for termination and '.' for padding."""
    digits = []
    while index:
        index, digit = divmod(index, 254)
        digits.append(digit + 1 if digit + 1 < ord('.') else digit + 2)
    unit = 2 if wide else 1
    if len(digits) > length // unit:
        fail(f'a text of {length} bytes is too short to stand apart from the others of its length')
    return struct.pack(f'<{length // unit}{"H" if wide else "B"}', *digits, *[ord('.')] * (length // unit - len(digits)))


def assembly_text(name, held):
    """Emit a NUL-terminated string under a public MASM label."""
    lines = [f'        public  {name}']
    held += b'\0'
    for at in range(0, len(held), 16):
        items, run = [], ''
        for byte in held[at:at + 16]:
            if 32 <= byte < 127 and byte != ord('"'):
                run += chr(byte)
                continue
            if run:
                items.append(f'"{run}"')
                run = ''
            items.append(f'0{byte:02x}h')
        if run:
            items.append(f'"{run}"')
        lines.append(f'{name if at == 0 else "":<23} db      ' + ', '.join(items))
    return '\n'.join(lines) + '\n'


def assembly_words(name, held):
    """Emit a MASM macro that writes up to four DWORDs per line."""
    lines = [f'{name} macro']
    for at in range(0, len(held), 16):
        words = struct.unpack_from(f'<{len(held[at:at + 16]) // 4}I', held, at)
        lines.append('        dd      ' + ', '.join(f'0{word:08x}h' for word in words))
    return '\n'.join(lines + ['endm']) + '\n'


def assembly(source, kinds, rows, held):
    """Assembly sources can import narrow strings and word arrays."""
    texts, words = [], []
    for row in rows:
        if row.kind == 'text':
            texts.append(assembly_text(row.name, held(row)))
        elif row.kind == 'words':
            words.append(assembly_words(row.name, held(row)))
        else:
            fail(f'{row.where}: {row.name} is a {row.kind}, and an assembly source takes only texts of char and words')
    return needed(source, kinds, texts, words)


def refuse_words(row):
    """Reserve word arrays for assembly."""
    if row.kind == 'words':
        fail(f'{row.where}: {row.name} is words, which only an assembly source writes as they are')


def float_text(held):
    """Return a decimal that round-trips to the same bits, or None for NaN or infinity."""
    value, = struct.unpack('<d' if len(held) == 8 else '<f', held)
    if value != value or value in (float('inf'), float('-inf')):
        return None
    if len(held) == 8:
        return repr(value)
    for digits in range(1, 10):
        written = f'{value:.{digits}g}'
        try:
            if struct.pack('<f', float(written)) == held:
                return repr(float(written)) + 'f'
        except OverflowError:
            # Rounding can overflow near the largest float. Try more digits.
            continue


class Writer:
    """Write C or C++ initializers using the first symbol at each address."""

    def __init__(self, cpp, names):
        self.cpp, self.names = cpp, names

    def scalar(self, kind, held, where):
        """Convert a scalar to a literal or a symbolic pointer.

        A failure names the field without its value, so a log can be shared."""
        if kind.kind == 'pointer':
            word, = struct.unpack('<I', held)
            if word == 0:
                return '0'
            name = self.names.get(word)
            if name is None or not re.fullmatch(r'[A-Za-z_]\w*(?:::\w+)*', name):
                fail(f'{where} is a pointer, and the game\'s leads where symbols.txt gives no name a source can write')
            if kind.spelled == 'function *':
                return name
            # The same cast handles addresses of arrays and single objects.
            return f'({kind.spelled})&{name}' if self.cpp else f'(void *)&{name}'
        if kind.kind == 'float':
            written = float_text(held)
            if written is None:
                fail(f'{where} is a {kind.spelled}, and the game\'s bytes there are no number')
            return written
        if kind.kind == 'bool':
            if held not in (b'\0', b'\1'):
                fail(f'{where} is a bool, and the game\'s byte there is neither 0 nor 1')
            return ('true' if held[0] else 'false') if self.cpp else str(held[0])
        signed = kind.kind in ('signed', 'char', 'enum')
        value = int.from_bytes(held, 'little', signed=signed)
        if kind.kind == 'enum':
            if value in kind.enumerators:
                return kind.enumerators[value]
            return f'({kind.spelled}){value}' if self.cpp else f'(enum {kind.spelled}){value}'
        suffix = ('i64' if signed else 'ui64') if kind.size == 8 else ''
        if signed and value == -(1 << (8 * kind.size - 1)) and kind.size >= 4:
            # The positive magnitude of a signed minimum exceeds its type.
            return f'(-{-(value + 1)}{suffix} - 1)'
        if signed:
            return f'{value}{suffix}'
        return f'{value:#x}{suffix}' if value > 9 else f'{value}{suffix}'

    def initializer(self, kind, held, where, top=False):
        """The source supplies the outer braces. Use explicit nested braces
        for aggregates, including anonymous structs and unions, to keep
        the compiler from assigning a subobject's braces to its parent."""
        if isinstance(kind, Scalar):
            return self.scalar(kind, held, where)
        if isinstance(kind, Array):
            flat = kind.element
            while isinstance(flat, Array):
                flat = flat.element
            if isinstance(flat, Scalar):
                items = [self.scalar(flat, held[at:at + flat.size], f'{where}+{at:#x}') for at in range(0, kind.size, flat.size)]
                if not top:
                    return '{ ' + ', '.join(items) + ' }'
                each = PER_LINE.get(flat.size, 8)
                return ',\n'.join(', '.join(items[at:at + each]) for at in range(0, len(items), each))
            size = kind.element.size
            items = [self.initializer(kind.element, held[at:at + size], f'{where}+{at:#x}') for at in range(0, kind.size, size)]
            return ',\n'.join(items) if top else '{ ' + ', '.join(items) + ' }'
        items = []
        for member in kind.members[:1] if kind.union else kind.members:
            part = held[member.offset:member.offset + member.type.size]
            if member.width:
                bits = int.from_bytes(part, 'little') >> member.bit & (1 << member.width) - 1
                items.append(str(bits))
            else:
                items.append(self.initializer(member.type, part, f'{where}+{member.offset:#x}'))
        return ', '.join(items) if top else '{ ' + ', '.join(items) + ' }'

    def padding(self, kind, held, where):
        """Reject nonzero padding. The compiler always fills it with zeros.
        A bit-field initializes only its own bits of the storage unit."""
        covered = bytearray(len(held))
        for at, bits in self.leaves(kind, 0):
            covered[at] |= bits
        for at, (byte, kept) in enumerate(zip(held, covered)):
            if byte & ~kept:
                fail(f'{where} has padding at +{at:#x} where the game has data: its type is not the game\'s')

    def leaves(self, kind, offset):
        """Yield the offset and bit mask of each initialized byte, using the first union member."""
        if isinstance(kind, Scalar):
            for at in range(kind.size):
                yield offset + at, 0xff
        elif isinstance(kind, Array):
            for at in range(0, kind.size, kind.element.size):
                yield from self.leaves(kind.element, offset + at)
        else:
            for member in kind.members[:1] if kind.union else kind.members:
                if member.width:
                    bits = (1 << member.width) - 1 << member.bit
                    for at in range(member.type.size):
                        yield offset + member.offset + at, bits >> 8 * at & 0xff
                else:
                    yield from self.leaves(member.type, offset + member.offset)


def scalar_at(kind, offset, size):
    """Find a scalar of the requested width at offset, or return None."""
    if isinstance(kind, Scalar):
        return kind if offset == 0 and kind.size == size else None
    if isinstance(kind, Array):
        return scalar_at(kind.element, offset % kind.element.size, size) if offset < kind.size else None
    for member in kind.members:
        if member.offset <= offset < member.offset + member.type.size and not member.width:
            found = scalar_at(member.type, offset - member.offset, size)
            if found:
                return found
    return None


def write(source, directory, files):
    """Update changed includes and list the outputs in the completion stamp."""
    folder = Path(directory) / Path(source).parts[0] / stem(source)
    for name, text in files.items():
        path = folder / name
        if not path.is_file() or path.read_bytes() != text.encode('latin-1'):
            save(path, text.encode('latin-1'))
    mark = Path(directory) / f'{source}.ok'
    outputs = [folder / name for name in files]
    save(mark, (' '.join(map(str, outputs)) + '\n').encode())


def stub(source, text, rows):
    """Generate same-size string placeholders and zero initializers."""
    bodies, kinds = included(source, text)
    counts = {}

    def held(row):
        if row.kind in ('number', 'words'):
            return bytes(row.length)
        counts[row.length, row.kind] = counts.get((row.length, row.kind), 0) + 1
        return placeholder(counts[row.length, row.kind], row.length, row.kind == 'wide')

    if source.endswith('.asm'):
        return assembly(source, kinds, rows, held)
    files = {f'{name}.inc': '0\n' for name in bodies}
    texts, numbers = [], []
    for row in rows:
        refuse_words(row)
        if row.kind == 'number':
            numbers.append(f'#define {row.name} 0\n')
        else:
            texts.append(f'#define {row.name} {(wide_quoted if row.kind == "wide" else quoted)(held(row))}\n')
    files.update(needed(source, kinds, texts, numbers))
    return files


def needed(source, kinds, texts, numbers):
    """Write empty macro files when requested and reject macros missing an include."""
    files = {}
    for name, lines in (('text', texts), ('values', numbers)):
        if lines and name not in kinds:
            fail(f'{source}: data.txt gives it macros of {name}.inc, which it doesn\'t include')
        if name in kinds:
            files[f'{name}.inc'] = ''.join(lines)
    return files


def reader(source, game, table, code=None):
    """Restrict initializers to data in one section, up to the next symbol."""
    starts = sorted({row.address for row in table})
    if code is None:
        code = code_ranges()

    def read(address, size, what):
        end = address + size
        where = f'{source}: {what} [{address:#010x}, {end:#010x})'
        section = game.section_of(address)
        if size <= 0 or not section or end > section.start + section.size or section.flags & INSERTED:
            fail(f'{where} must lie within one linked section')
        for first, last in code:
            if address < last and first < end:
                fail(f'{where} overlaps code [{first:#010x}, {last:#010x})')
        index = bisect.bisect_right(starts, address)
        if index < len(starts) and end > starts[index]:
            fail(f'{where} crosses the next symbol at {starts[index]:#010x}')
        stored = section.start + section.stored
        if end > stored:
            # The encoder command buffer holds 24 DWORDs. The loader zero-fills the last
            # five.
            if not (source == 'sdk/dsound/ep_dsp.cpp' and what == 'ep_commands' and section.name == 'DOLBY'
                    and size == 24 * 4 and end == section.start + section.size and end - stored == 5 * 4):
                fail(f'{where} extends past the stored bytes of {section.name} at {stored:#010x}')
        held = game.read(address, size)
        if held is None or len(held) != size:
            fail(f'{where} could not be read in full')
        return held

    return read


def text_held(row, held):
    """Reject an embedded terminator in a narrow or wide string."""
    unit = 2 if row.kind == 'wide' else 1
    if bytes(unit) in [held[at:at + unit] for at in range(0, len(held), unit)]:
        fail(f'{row.where}: the game\'s text at {row.address:#010x} ends inside its {row.length} bytes')
    return held


def assembly_full(source, text, rows, game):
    """Read the strings and word arrays used by one assembly source."""
    _, kinds = included(source, text)
    read = reader(source, game, symbols())

    def held(row):
        taken = read(row.address, row.length, row.name)
        return taken if row.kind == 'words' else text_held(row, taken)

    return assembly(source, kinds, rows, held)


def full(source, text, rows, probe, game, *, table=None, code=None):
    """Build the source's initializers using the types in its probe."""
    bodies, kinds = included(source, text)
    debug = probe if isinstance(probe, codeview.Debug) else codeview.Debug(probe)
    if table is None:
        table = symbols()
    placed = {row.name: row.address for row in table}
    # The table may use either the decorated or the source name.
    variables = {}
    for symbol, variable in debug.variables.items():
        address = placed.get(symbol, placed.get(spelled(symbol)))
        if variable.defined and address is not None:
            variables.setdefault(variable.name, []).append((address, debug.type(variable.type), symbol))
    writer = Writer(source.endswith('.cpp'), {row.address: row.name for row in reversed(table)})
    files = {}
    read = reader(source, game, table, code)
    for name in bodies:
        found = variables.get(name, [])
        if len(found) != 1:
            fail(f'{source}: it defines {len(found) or "no"} variables named {name} that symbols.txt places, '
                 f'and it includes the body of one')
        address, kind, _ = found[0]
        held = read(address, kind.size, name)
        where = f'{source}: {name}'
        writer.padding(kind, held, where)
        files[f'{name}.inc'] = writer.initializer(kind, held, where, top=True) + '\n'
    texts, numbers = [], []
    holders = sorted((holder for found in variables.values() for holder in found), key=lambda holder: holder[0])
    for row in rows:
        refuse_words(row)
        held = read(row.address, row.length, row.name)
        if row.kind == 'number':
            holder = next(((at, kind, name) for at, kind, name in reversed(holders) if at <= row.address < at + kind.size), None)
            kind = holder and scalar_at(holder[1], row.address - holder[0], row.length)
            if kind is None:
                fail(f'{row.where}: {row.name} is no number of {row.length} bytes in a variable {source} defines')
            numbers.append(f'#define {row.name} {writer.scalar(kind, held, row.name)}\n')
            continue
        text_held(row, held)
        texts.append(f'#define {row.name} {wide_quoted(held) if row.kind == "wide" else quoted(held)}\n')
    files.update(needed(source, kinds, texts, numbers))
    return files


def main():
    arguments = sys.argv[1:]
    stubbed = arguments[:1] == ['--stub']
    given = arguments[1:] if stubbed else arguments
    if len(given) != (2 if stubbed else 3 if given[:1] and given[0].endswith('.asm') else 4):
        fail(__doc__.split('\n\n')[1].strip())
    source, directory = given[:2]
    text = Path(source).read_text('latin-1')
    rows = [row for row in macros() if row.source == source]
    if stubbed:
        write(source, directory, stub(source, text, rows))
    elif source.endswith('.asm'):
        write(source, directory, assembly_full(source, text, rows, Xbe(arguments[2])))
    else:
        write(source, directory, full(source, text, rows, arguments[2], Xbe(arguments[3])))


if __name__ == '__main__':
    main()
