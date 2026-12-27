"""Print verified function and data counts by library.

    python3 tools/progress.py IMAGE MAP REPORT
"""

import argparse
from collections import defaultdict
from pathlib import Path

import report
from config import code_ranges, fail, splits, symbols
from image import Image, function_rows, spelled
from record import owners

LIBRARIES = {'adx': 'ADX', 'd3d8': 'Direct3D', 'd3dx': 'D3DX', 'dsound': 'DirectSound', 'libcmt': 'C runtime',
             'libcpmt': 'C++ library', 'sofdec': 'Sofdec', 'xapi': 'XAPI', 'xboxkrnl': 'Kernel imports',
             'xgraphics': 'XGraphics', 'xnet': 'XNet', 'xonline': 'XOnline', 'xpp': 'XPP'}
GAME = 'The game'


def part(source):
    """Group each source under the game or its SDK library."""
    parts = Path(source).parts
    if parts[0] == 'src':
        return GAME
    return LIBRARIES.get(parts[1], f'sdk/{parts[1]}') if len(parts) > 2 else 'sdk'


def count(rows, sources, ranges, image):
    """Count aliases once. A missing function must never count as data."""
    functions = function_rows(rows, ranges)
    sizes = {}
    for item in image.symbols:
        if not item.function or not image.in_code(item.address):
            continue
        end = image.code_end(item.address)
        end = min(end, image.next_symbol(item.address) or end)
        body = image.read(item.address, end - item.address)
        if body is None:
            fail(f'{item.symbol}: unreadable function')
        sizes[item.symbol] = sizes[spelled(item.symbol)] = len(body.rstrip(b'\xcc'))
    by_address = {}
    for row in functions:
        if not sizes.get(row.name):
            fail(f'{row.name}: missing or empty function in the link map')
        by_address.setdefault(row.address, sizes[row.name])
    owner = owners(sources)
    totals = defaultdict(lambda: [0, 0, 0])
    for address in sorted({row.address for row in rows}):
        source = owner(address)
        tally = totals[part(source) if source else 'Outside source ranges']
        if address in by_address:
            tally[0] += 1
            tally[1] += by_address[address]
        else:
            tally[2] += 1
    return totals


def main():
    parser = argparse.ArgumentParser(usage=__doc__.split('\n\n')[1].strip())
    for name in ('image', 'map', 'report'):
        parser.add_argument(name)
    args = parser.parse_args()
    rows = symbols()
    report.checked(args.report, rows)
    totals = count(rows, splits(), code_ranges(), Image(args.image, args.map))
    print(f'{"Component":24} {"Functions":>10} {"Code bytes":>13} {"Other addresses":>17}')
    totals['Total'] = [sum(column) for column in zip(*totals.values())]
    for name in sorted(totals, key=lambda name: (name == 'Total', name != GAME, name)):
        functions, size, data = totals[name]
        print(f'{name:24} {functions:10,} {size:13,} {data:17,}')


if __name__ == '__main__':
    main()
