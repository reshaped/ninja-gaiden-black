"""Read variable sizes and function references from compiler probes.

The build compiles each C and C++ source separately with the stub
includes, /GL- and /Z7. In build/probe/SOURCE.obj, CodeView records
variable types and each function's relocations identify its references.
"""

from pathlib import Path
from typing import NamedTuple

import codeview
from config import fail


class Probes(NamedTuple):
    """Variable sizes, element sizes and function references, keyed by symbol.

    For a scalar, the element size equals the full size. Each object that
    defines a function contributes a separate list of relocations.
    """

    sizes: dict
    elements: dict
    references: dict


def read(directory, sources):
    """Read directory/SOURCE.obj for every C and C++ file in sources.

    A missing probe stops the build. For C common symbols, use the largest
    definition, as the linker does. If no probe defines a variable, use its
    largest declaration. Skip import slots because their declarations
    describe the pointee.
    """
    sizes, elements, references, named = {}, {}, {}, {}
    for source in sources:
        if not source.endswith(('.c', '.cpp')):
            continue
        path = Path(directory) / f'{source}.obj'
        if not path.is_file():
            fail(f'{path}: no probe of {source}')
        debug = codeview.Debug(path)
        for symbol, variable in debug.variables.items():
            if variable.defined:
                measure(debug, symbol, sizes, elements)
            elif not symbol.startswith('__imp_'):
                named.setdefault(path, []).append(symbol)
        for symbol, section in debug.section.items():
            references.setdefault(symbol, []).append(debug.references.get(section, []))
    declared_sizes, declared_elements = {}, {}
    for path, symbols in named.items():
        symbols = [symbol for symbol in symbols if symbol not in sizes]
        if symbols:
            debug = codeview.Debug(path)
            for symbol in symbols:
                measure(debug, symbol, declared_sizes, declared_elements)
    return Probes(sizes | declared_sizes, elements | declared_elements, references)


def measure(debug, symbol, sizes, elements):
    """Keep the largest size seen for symbol and record its element size."""
    kind = debug.type(debug.variables[symbol].type)
    sizes[symbol] = max(sizes.get(symbol, 0), kind.size)
    elements[symbol] = kind.element.size if isinstance(kind, codeview.Array) else kind.size


def names(probed, symbol):
    """Collect offsets by symbol for a function and its callees.

    Follow relative references because the compiler can inline a callee
    and bring its data references into the caller.
    """
    found, seen, waiting = {}, set(), [symbol]
    while waiting:
        function = waiting.pop()
        if function in seen:
            continue
        seen.add(function)
        for references in probed.references.get(function, ()):
            for named, distance, relative in references:
                if relative:
                    waiting.append(named)
                else:
                    found.setdefault(named, set()).add(distance)
    return found
