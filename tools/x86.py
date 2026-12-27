"""Recognize 32-bit x86 operands that may contain an address.

compare.py checks the bytes just before a candidate word for instruction
encodings emitted by the compiler. A match is a hint. This check cannot
establish where the instruction starts.
"""

# These mov and push opcodes take a 32-bit address or immediate directly.
ADDRESSED = {0xa0, 0xa1, 0xa2, 0xa3, 0x68, *range(0xb8, 0xc0)}
# Arithmetic, imul and mov can take an immediate after a register ModR/M.
IMMEDIATE = {0x81, 0x69, 0xc7}
# The compiler also emits memory operands with a 32-bit displacement.
# For two-byte opcodes such as movzx, only the byte after 0x0f appears here.
MODRM = {0x01, 0x03, 0x09, 0x0b, 0x21, 0x23, 0x29, 0x2b, 0x31, 0x33, 0x39, 0x3b, 0x80, 0x81, 0x83, 0x84, 0x85, 0x88,
         0x89, 0x8a, 0x8b, 0x8d, 0xc6, 0xc7, 0xd8, 0xd9, 0xdc, 0xdd, 0xfe, 0xff, 0x10, 0x11, 0x28, 0x58, 0x59, 0x5c,
         0x5e, 0xb6, 0xb7, 0xbe, 0xbf}


def operand(code, at):
    """Check for an instruction encoding with a 32-bit operand at code[at].

    Recognize direct addresses, immediate values and displacements after
    a ModR/M byte and optional SIB byte.
    """
    if code[at - 1] in ADDRESSED or at >= 2 and code[at - 1] & 0xc7 == 0x05:
        return True
    if at >= 2 and code[at - 2] in IMMEDIATE and code[at - 1] & 0xc0 == 0xc0:
        return True
    if at >= 2 and code[at - 2] in MODRM and code[at - 1] & 0xc0 == 0x80 and code[at - 1] & 7 != 4:
        return True
    modrm, sib = code[at - 2], code[at - 1]
    return at >= 3 and code[at - 3] in MODRM and modrm & 7 == 4 and \
        (modrm & 0xc0 == 0x80 or modrm & 0xc0 == 0 and sib & 7 == 5)
