"""Write XBE headers and sections in the order used by the SDK image builder.

The certificate follows the image header. Next come the section headers, page
counters, section names, library versions, linked filename and path, and logo.

On disk, each section starts on a page boundary and ends at its last nonzero
32-bit word. The section header stores a SHA-1 digest over the byte count (a
little-endian DWORD) followed by the stored bytes.
"""

import hashlib
import struct
from typing import NamedTuple

from config import fail
from xbe import EXECUTABLE, HEAD_READ_ONLY, INSERTED, PRELOAD, SECTION_HEADER, TAIL_READ_ONLY, WRITABLE

IMAGE_HEADER, CERTIFICATE = 0x184, 0x1ec
PAGE, PACK = 0x1000, 0x20
# Certificate offsets by field name in xbe.toml.
FACTS = {'time': 4, 'title_id': 8, 'title': 0xc, 'alternate_title_ids': 0x5c, 'lan_key': 0xb0, 'signature_key': 0xc0,
         'alternate_signature_keys': 0xd0, 'code_encryption_key': 0x1dc}


class Part(NamedTuple):
    """One XBE section. A writable value of None marks an inserted file."""

    name: str
    start: int
    size: int
    held: bytearray
    writable: object


class Told(NamedTuple):
    """Header inputs for the image builder.

    image and certificate map field names to integers or raw bytes.
    libraries holds the version records from xbe.toml. wide holds the
    linked filename in two-byte characters.
    """

    image: dict
    certificate: dict
    libraries: list
    wide: bytes
    path: bytes
    logo: bytes


def up(value, to):
    return -(-value // to) * to


def words(out, at, named):
    """Write the values from (name, value) pairs as 32-bit words in out."""
    struct.pack_into(f'<{len(named)}I', out, at, *(value & 0xffffffff for _, value in named))


def headers_size(told, names, counters):
    """Size the header in bytes, including section names and page counters."""
    at = IMAGE_HEADER + CERTIFICATE + SECTION_HEADER * len(names) + 2 * counters
    at += sum(len(name) + 1 for name in names)
    at = up(at, 4) + 16 * len(told.libraries)
    return up(at + len(told.wide) + 2 + len(told.path) + 1 + len(told.logo), 4)


def first(told, base, names):
    """Return the first page address after the largest possible header.

    Each section can require up to two page counters.
    """
    return base + up(headers_size(told, names, 2 * len(names)), PAGE)


def counted(parts):
    """Return each section's pair of page counter indices and the total count.

    Adjacent sections share a counter if one ends on the page where the
    next begins. A section on a single page uses one counter for both ends.
    """
    counters, slots, last_page = [], 0, None
    for part in parts:
        head, tail = part.start // PAGE, (part.start + max(part.size, 1) - 1) // PAGE
        if head != last_page:
            slots += 1
        first_slot = slots - 1
        if tail != head:
            slots += 1
        counters.append((first_slot, slots - 1))
        last_page = tail
    return counters, slots


def flags(parts, index):
    """Compute the XBE section flags, including page permissions.

    A boundary page stays writable if this section or a neighbor sharing
    that page needs write access.
    """
    part = parts[index]
    kind = INSERTED if part.writable is None else WRITABLE * part.writable | PRELOAD | EXECUTABLE
    if not kind & WRITABLE:
        before = parts[index - 1] if index else None
        after = parts[index + 1] if index + 1 < len(parts) else None
        if not (before and (before.start + max(before.size, 1) - 1) // PAGE == part.start // PAGE and before.writable):
            kind |= HEAD_READ_ONLY
        if not (after and after.start // PAGE == (part.start + max(part.size, 1) - 1) // PAGE and after.writable):
            kind |= TAIL_READ_ONLY
    return kind


def write(told, base, parts):
    """Build the XBE at base from the supplied header fields and sections."""
    names = [part.name for part in parts]
    at_sections = IMAGE_HEADER + CERTIFICATE
    at_counters = at_sections + SECTION_HEADER * len(names)
    counters, slots = counted(parts)
    size_of_headers = headers_size(told, names, slots)
    if base + up(size_of_headers, PAGE) != parts[0].start:
        fail('the headers took another page than this laid the image out for')

    out = bytearray(up(size_of_headers, PAGE))
    at_names = at_counters + 2 * slots
    name_at, at = [], at_names
    for name in names:
        name_at.append(at)
        out[at:at + len(name)] = name.encode('latin-1')
        at += len(name) + 1
    at_libraries = up(at, 4)
    at_wide = at_libraries + 16 * len(told.libraries)
    at_path = at_wide + len(told.wide) + 2
    at_logo = at_path + len(told.path) + 1
    out[at_wide:at_wide + len(told.wide)] = told.wide
    out[at_path:at_path + len(told.path)] = told.path
    out[at_logo:at_logo + len(told.logo)] = told.logo
    for index, library in enumerate(told.libraries):
        at = at_libraries + 16 * index
        out[at:at + 8] = library['name'].encode().ljust(8, b'\0')
        struct.pack_into('<4H', out, at + 8, 1, 0, library['build'], library['qfe'] | library['approved'] << 13)
    named = [library['name'] for library in told.libraries]

    image = told.image
    end = max(part.start + part.size for part in parts)
    out[0:4] = b'XBEH'
    words(out, 0x104, [('base', base), ('size of the headers', size_of_headers), ('size of the image', up(end, PACK) - base),
                       ('size of the image header', IMAGE_HEADER), ('time', 0), ('certificate', base + IMAGE_HEADER),
                       ('sections', len(parts))])
    out[0x114:0x118] = image['time']
    words(out, 0x120, [('section headers', base + at_sections), ('init flags', image['init_flags']),
                       ('entry', image['entry']), ('thread data', image['thread_data']),
                       ('stack', image['stack_commit']), ('heap reserve', image['heap_reserve']),
                       ('heap commit', image['heap_commit']), ('linked image base', image['linked_base']),
                       ('linked image size', image['linked_size']), ('linked checksum', image['linked_checksum']),
                       ('linked time', 0), ('linked path', base + at_path),
                       ('linked file name', base + at_path + len(told.path) - len(told.wide) // 2)])
    out[0x148:0x14c] = image['pe_time']
    words(out, 0x154, [('linked file name, wide', base + at_wide), ('kernel thunks', image['kernel_thunks']),
                       ('nonkernel imports', 0), ('libraries', len(told.libraries)),
                       ('library versions', base + at_libraries if told.libraries else 0),
                       ('kernel library', base + at_libraries + 16 * named.index('XBOXKRNL') if 'XBOXKRNL' in named else 0),
                       ('XAPI library', base + at_libraries + 16 * named.index('XAPILIB') if 'XAPILIB' in named else 0),
                       ('logo', base + at_logo), ('logo size', len(told.logo)), ('unused', 0),
                       ('unused', 0), ('CodeView record', image.get('codeview', 0))])

    certificate = told.certificate
    struct.pack_into('<I', out, IMAGE_HEADER, CERTIFICATE)
    for name, offset in FACTS.items():
        held = certificate[name]
        out[IMAGE_HEADER + offset:IMAGE_HEADER + offset + len(held)] = held
    words(out, IMAGE_HEADER + 0x9c, [(name, certificate[name]) for name in
                                     ('allowed_media', 'game_region', 'game_ratings', 'disk_number', 'version')])
    words(out, IMAGE_HEADER + 0x1d0, [('size', CERTIFICATE), ('online service', certificate['online_service']),
                                      ('security flags', certificate['security_flags'])])

    # Align sections to file pages. Skip page padding when computing the length and
    # digest.
    body = bytearray()
    for index, part in enumerate(parts):
        stored = bytes(part.held[:part.size])
        stored = stored[:up(len(stored.rstrip(b'\0')), 4)]
        at = at_sections + SECTION_HEADER * index
        words(out, at, [('flags', flags(parts, index)), ('start', part.start), ('size', part.size),
                        ('file offset', len(out) + len(body)), ('stored', len(stored)), ('name', base + name_at[index]),
                        ('references', 0), ('first page counter', base + at_counters + 2 * counters[index][0]),
                        ('last page counter', base + at_counters + 2 * counters[index][1])])
        out[at + 0x24:at + 0x38] = hashlib.sha1(struct.pack('<I', len(stored)) + stored).digest()
        body += stored + bytes(up(len(stored), PAGE) - len(stored))
    return bytes(out + body)
