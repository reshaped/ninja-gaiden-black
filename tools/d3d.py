"""Give the Direct3D compiler named data segments for the link.

Direct3D uses /GL, so there are no native data sections to divide. Emit
copies of its translation units with section pragmas, retaining all source
definitions. The $ suffix orders variables inside a segment. LINK merges
the segments in name order, interleaving variables and literal pools.
"""

import re

from config import fail

# The declaration forms used by the globals in this library. Limit matches
# to definitions at the left margin and to names in the D3D data ranges.
DEFINITION = re.compile(r'^(?!extern )(?:unsigned )?\w+ \*?(\w+)(?:\[[^\]]*\])*\s*[=;]')
# Three const groups precede the library's usual D3D_RD pool.
CONSTANTS = {'sdk/d3d8/transform_light.cpp': 'D3D_B$003d4bf8',
             'sdk/d3d8/push/run.cpp': 'D3D_E', 'sdk/d3d8/gpu/error.cpp': 'D3D_G'}
# Ends of the four initialized data groups, before each pool.
INITIALIZED = [(0x3d4bf0, 'A'), (0x3d4e90, 'C'), (0x3d52e0, 'F'), (0x3d5d10, 'H')]


def directives(source, text, table, seen):
    lines = []
    for line in text.splitlines(keepends=True):
        found = DEFINITION.match(line)
        if found and (name := found[1]) in table:
            if name in seen:
                fail(f'{source}: second definition of {name}')
            seen.add(name)
            address = table[name]
            group = next((group for end, group in INITIALIZED if address < end), 'ZI')
            kind = 'bss' if group == 'ZI' else 'data'
            lines.append(f'#pragma {kind}_seg("D3D_{group}${address:08x}")\n')
        # The newline is also used by crt0msg.c. Keep the two longer
        # formats in D3D and let LINK pool the newline in .rdata. The
        # compiler takes a literal's segment from its enclosing function.
        if source == 'sdk/d3d8/gpu/error.cpp':
            if line.startswith('void __stdcall gpu_error_report'):
                lines.extend(['#pragma const_seg(".rdata")\n',
                              'static __forceinline const char *line_end() { return ERROR_LINE_END_TEXT; }\n',
                              '#pragma const_seg("D3D_G")\n'])
            line = line.replace('d3d_debug_print(ERROR_LINE_END_TEXT)', 'd3d_debug_print(line_end())')
        lines.append(line)
        if line.strip() == '#include "d3d8/section.h"' and source in CONSTANTS:
            lines.append(f'#pragma const_seg("{CONSTANTS[source]}")\n')
    return ''.join(lines)
