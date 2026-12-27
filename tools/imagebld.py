"""Build an unsigned Xbox executable from a linked PE and its map.

    python3 tools/imagebld.py IMAGE MAP GAME OUT
    python3 tools/imagebld.py --stub IMAGE MAP OUT

config/xbe.toml describes the build settings and the file ranges copied
from GAME. The stub build substitutes zeros of the same length.

Rebase the retained PE sections to the page after the Xbox headers.
The loader can supply an all-zero TLS template from the directory size.
Discard the original template, import directory and relocations.

The library table (.XTLID) records SDK function numbers and addresses.
Resolve those addresses in the new image and leave an unresolved entry
at zero for verify.py to report. The PE checksum uses the original link
time. executable.py writes the headers, section digests and file padding.
"""

import struct
import sys
import tomllib

import executable
from config import CONFIG, content, fail, hexa, save, symbols
from executable import PACK, Part, Told, up
from image import IMPORTS, THREAD_DATA, Image, spelled
from xbe import ENTRY_KEY, THUNK_KEY

# PE section flags.
DISCARDABLE, PE_WRITABLE = 0x02000000, 0x80000000
# PE debug directory index and CodeView record type.
IMAGE_DIRECTORY_ENTRY_DEBUG = 6
IMAGE_DEBUG_TYPE_CODEVIEW = 2
# Byte offsets from the PE signature.
HEAP, CHECKSUM = 104, 88
# File inputs copied into fixed-width fields. Other inputs, such as the
# logo and debug path, contribute their own length to the header layout.
FIELD_SIZES = {
    'image.time': 4, 'pe.time': 4, 'pe.pdb_id': 16,
    'certificate.time': 4, 'certificate.title_id': 4, 'certificate.title': 80,
    'certificate.alternate_title_ids': 64, 'certificate.lan_key': 16, 'certificate.signature_key': 16,
    'certificate.alternate_signature_keys': 256, 'certificate.code_encryption_key': 16,
}


def checksum(data, field):
    """Compute LINK's /RELEASE checksum with the checksum field cleared."""
    data = data[:field] + bytes(4) + data[field + 4:]
    total = sum(word for word, in struct.iter_unpack('<H', data + bytes(len(data) % 2)))
    while total >> 16:
        total = (total & 0xffff) + (total >> 16)
    return total + len(data)


def fact(game, declared, name):
    """Read one file interval. The stub uses zeros of the declared size."""
    where = f'config/xbe.toml: {name}'
    if not isinstance(declared, dict) or set(declared) != {'offset', 'size'}:
        fail(f'{where}: expected {{ offset = ..., size = ... }}')
    offset, size = declared['offset'], declared['size']
    if type(offset) is not int or type(size) is not int or offset < 0 or not 0 < size < 1 << 32 or offset + size > 1 << 32:
        fail(f'{where}: expected a nonnegative file offset and a positive byte count within 32 bits')
    if name in FIELD_SIZES and size != FIELD_SIZES[name]:
        fail(f'{where}: expected {FIELD_SIZES[name]} bytes, got {size}')
    if name == 'image.debug_name' and size % 2:
        fail(f'{where}: expected a whole number of two-byte characters')
    if game is None:
        return bytes(size)
    if offset + size > len(game):
        fail(f'{where}: [{offset:#x}, {offset + size:#x}) extends past the file end at {len(game):#x}')
    return game[offset:offset + size]


def settings(game=None, path=CONFIG / 'xbe.toml'):
    """Read the build settings and resolve file references before laying out the image."""
    try:
        said = tomllib.loads(content(path).decode())
    except (tomllib.TOMLDecodeError, UnicodeDecodeError) as error:
        fail(f'{path}: {error}')
    for section in ('library', 'inserted'):
        if not isinstance(said.get(section, []), list):
            fail(f'{path}: expected an array of {section} tables')
    for index, library in enumerate(said.get('library', []), 1):
        name = library.get('name') if isinstance(library, dict) else None
        if not isinstance(name, str) or not name.isascii() or not 1 <= len(name) <= 8:
            fail(f'{path}: library {index} needs a name of one to eight ASCII bytes')
        for field, bits in (('build', 16), ('qfe', 13), ('approved', 3)):
            value = library.get(field)
            if type(value) is not int or not 0 <= value < 1 << bits:
                fail(f'{path}: library {index} requires an unsigned {bits}-bit {field}')
    for section, fields in (('image', ('time', 'debug_name', 'debug_path')),
                            ('pe', ('time', 'pdb_id', 'pdb_path')), ('certificate', executable.FACTS)):
        group = said.get(section)
        if not isinstance(group, dict):
            fail(f'{path}: expected a [{section}] table')
        for name in fields:
            group[name] = fact(game, group.get(name), f'{section}.{name}')
    for section, words in (('image', ('base', 'init_flags', 'stack_commit')),
                           ('certificate', ('allowed_media', 'game_region', 'game_ratings', 'disk_number',
                                            'version', 'online_service', 'security_flags'))):
        for name in words:
            value = said[section].get(name)
            if type(value) is not int or not 0 <= value < 1 << 32:
                fail(f'{path}: expected an unsigned 32-bit {section}.{name}')
    said['logo'] = fact(game, said.get('logo'), 'logo')
    inserted = []
    for index, file in enumerate(said.get('inserted', []), 1):
        where = f'inserted file {index}'
        if not isinstance(file, dict) or type(file.get('addresses', False)) is not bool:
            fail(f'{path}: invalid {where} descriptor')
        name = fact(game, file.pop('name', None), f'{where} name')
        addresses = file.pop('addresses', False)
        payload = fact(game, file, where)
        if addresses and (len(payload) < 8 or len(payload) % 8):
            fail(f'{path}: {where}: expected an eight-byte header and whole address pairs')
        inserted.append((name.decode('latin-1'), bytearray(payload), addresses))
    said['inserted'] = inserted
    return said


def codeview(image, moved):
    """Rebase the CodeView address. The link carries the original debug
    directory as a named COFF contribution, without writing a PDB."""
    start, size = image.directories[IMAGE_DIRECTORY_ENTRY_DEBUG]
    if not start and not size:
        for placed in image.symbols:
            if placed.symbol == '_retail_debug_directory':
                start, size = placed.address, 28
                break
    if size % 28:
        fail('invalid PE debug directory size')
    for offset in range(0, size, 28):
        kind, length, rva = struct.unpack('<III', image.read(start + offset + 12, 12))
        if kind == IMAGE_DEBUG_TYPE_CODEVIEW and length and rva:
            return image.base + rva + moved
    return 0


def kept(image):
    """Skip discardable sections and the all-zero TLS template."""
    parts = [Part(section.name, section.start, section.size, bytearray(image.read(section.start, section.size)),
                  bool(section.flags & PE_WRITABLE)) for section in image.sections if not section.flags & DISCARDABLE]
    template = next((part for part in parts if part.name == '.tls'), None)
    if template is not None and any(template.held):
        fail('the thread data\'s template holds a byte that isn\'t zero, which nothing shows the image builder took')
    return [part for part in parts if part is not template]


def thread_data(image, parts):
    """Clear the TLS template addresses and add its size to the zero-fill count."""
    start, _ = image.directories[THREAD_DATA]
    if not start:
        return
    part = next(part for part in parts if part.start <= start < part.start + part.size)
    at = start - part.start
    template_start, template_end, index, callbacks, zeros, characteristics = struct.unpack_from('<6I', part.held, at)
    struct.pack_into('<6I', part.held, at, 0, 0, index, callbacks, zeros + template_end - template_start, characteristics)


def move(image, parts, moved):
    """Apply the rebase delta to absolute references and section starts."""
    for address in image.relocated():
        part = next((part for part in parts if part.start <= address < part.start + len(part.held) - 3), None)
        if part is not None:
            at = address - part.start
            word, = struct.unpack_from('<I', part.held, at)
            struct.pack_into('<I', part.held, at, (word + moved) & 0xffffffff)
    thread_data(image, parts)
    return [part._replace(start=part.start + moved) for part in parts]


def library(held, image, moved, rows):
    """Write rebased .XTLID function addresses, using zero for unresolved symbols."""
    ours = {}
    for placed in image.symbols:
        ours.setdefault(placed.symbol, placed.address)
        ours.setdefault(spelled(placed.symbol), placed.address)
    for at in range(8, len(held) - 7, 8):
        address, = struct.unpack_from('<I', held, at + 4)
        name = rows.get(address)
        if ours.get(name) is None:
            print(f'imagebld: .XTLID names {hexa(address)}, ' + (f'{name}, which the image doesn\'t name' if name else
                  'where symbols.txt places nothing') + '; its pair holds 0', file=sys.stderr)
        struct.pack_into('<I', held, at + 4, ours[name] + moved if name in ours else 0)


def main():
    arguments = sys.argv[1:]
    stub = arguments[:1] == ['--stub']
    if len(arguments) != 4:
        fail(__doc__.split('\n\n')[1].strip())
    exe, mapped, target = (arguments[1], arguments[2], arguments[3]) if stub else (arguments[0], arguments[1], arguments[3])
    game = None if stub else content(arguments[2])
    image = Image(exe, mapped)
    told, base, parts = prepare(image, game)
    save(target, executable.write(told, base, parts))


def prepare(image, game):
    """Build the header inputs and loaded sections before final placement."""
    said = settings(game)
    base = said['image']['base']
    inserted = said['inserted']
    told = Told({}, {}, said.get('library', []), said['image']['debug_name'], said['image']['debug_path'], said['logo'])

    # Preserve the linker's spacing between sections. Inserted files follow them.
    parts = kept(image)
    moved = executable.first(told, base, [part.name for part in parts] + [name for name, _, _ in inserted]) - parts[0].start
    parts = move(image, parts, moved)
    end = max(part.start + part.size for part in parts)
    rows = {row.address: row.name for row in reversed(symbols())}
    for name, held, addresses in inserted:
        if addresses and game is not None:
            library(held, image, moved, rows)
        parts.append(Part(name, up(end, PACK), len(held), held, None))
        end = up(end, PACK) + len(held)

    # The PE checksum includes the link time.
    linked = bytearray(image.data)
    pe_time = said['pe']['time']
    linked[image.header + 8:image.header + 12] = pe_time
    imports, _ = image.directories[IMPORTS]
    thunks = struct.unpack('<I', image.read(imports + 16, 4))[0] + image.base + moved if imports else 0
    thread, _ = image.directories[THREAD_DATA]
    reserve, commit = struct.unpack_from('<II', image.data, image.header + HEAP)
    told.image.update(time=said['image']['time'], init_flags=said['image']['init_flags'],
                      entry=(image.entry + moved) ^ ENTRY_KEY, thread_data=thread + moved if thread else 0,
                      stack_commit=said['image']['stack_commit'], heap_reserve=reserve, heap_commit=commit,
                      linked_base=image.base + moved, linked_size=image.size,
                      linked_checksum=checksum(bytes(linked), image.header + CHECKSUM), pe_time=pe_time,
                      kernel_thunks=thunks ^ THUNK_KEY, codeview=codeview(image, moved))
    told.certificate.update(said['certificate'])
    return told, base, parts


if __name__ == '__main__':
    main()
