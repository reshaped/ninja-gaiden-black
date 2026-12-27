"""Build local initializers using the Xbox extractor and Clang i386 probes."""

from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import codeview
import coff
import config
import data
from image import spelled
from fixture_tables import arm_literals


class Probe(codeview.Debug):
    def members(self, name, index, record):
        super().members(name, index, record)
        if record.union:
            return
        # Clang flattens anonymous unions without MSVC's separate __unnamed
        # record. Only the first alternative participates in initialization.
        initialized = []
        end = 0
        for member in record.members:
            stop = member.offset + member.type.size
            if member.offset < end and not member.width:
                # A longer alternative contributes padding after the first
                # one. The normal padding check rejects nonzero bytes there.
                end = max(end, stop)
                continue
            initialized.append(member)
            end = max(end, stop)
        record.members[:] = initialized


def compile_probe(clang, root, source, includes):
    obj = includes / (source + ".obj")
    command = [clang, "-target", "i686-pc-windows-msvc", "-g", "-gcodeview",
               "-std=c++14" if source.endswith(".cpp") else "-std=c11",
               "-fms-extensions", "-fno-rtti", "-fdelayed-template-parsing",
               "-fno-eliminate-unused-debug-types", "-Dmain=xbox_entry", "-w",
               "-Wno-c++11-narrowing", "-Isrc", "-Isdk", "-Isdk/include",
               "-I" + str(root), "-Itools/msvc71/Include",
               "-I" + str(includes / "src"), "-I" + str(includes / "sdk")]
    if source.endswith(".cpp"):
        command.extend(["-Xclang", "-fno-wchar"])
    subprocess.run([*command, "-c", source, "-o", obj], check=True)
    return obj


def check_initializers(obj, bodies, addresses, game):
    """Round-trip the generated aggregates through the 32-bit compiler."""
    debug = Probe(obj)
    compiled = coff.Object(obj, obj.read_bytes())
    symbols = {symbol.index: symbol.name for group in compiled.symbols.values() for symbol in group}
    remaining = set(bodies)
    for number, group in compiled.symbols.items():
        for symbol in group:
            variable = debug.variables.get(symbol.name)
            if not variable or not variable.defined or variable.name not in remaining:
                continue
            name = variable.name
            address = addresses.get(symbol.name, addresses.get(spelled(symbol.name)))
            size = debug.type(variable.type).size
            section = compiled.sections[number]
            at = section.offset + symbol.value
            value = compiled.data[at:at + size] if section.offset else bytearray(size)
            for i in range(section.count):
                where, target, kind = struct.unpack_from("<IIH", compiled.data, section.relocations + i * 10)
                rel = where - symbol.value
                if 0 <= rel < size:
                    label = symbols[target]
                    base = addresses.get(label, addresses.get(spelled(label)))
                    if kind != 6 or base is None or rel + 4 > size:
                        config.fail(f"{obj}: unexpected reference to {label} in {name}")
                    addend, = struct.unpack_from("<I", value, rel)
                    struct.pack_into("<I", value, rel, base + addend & 0xffffffff)
            if address is None or game.read(address, size) != value:
                config.fail(f"{obj}: {name} did not reproduce the Xbox initializer")
            remaining.remove(name)
    if remaining:
        config.fail(f"{obj}: missing initializers {sorted(remaining)}")


def generate(clang, directory, manifest, executable):
    game = data.Xbe(executable)
    if sha256(game.data).hexdigest() != Path("SHA256SUMS").read_text().split()[0]:
        config.fail(f"{executable}: expected the original North American executable")
    rows = defaultdict(list)
    for row in config.macros():
        rows[row.source].append(row)
    table, code = config.symbols(), config.code_ranges()
    addresses = {item.name: item.address for item in table}
    sources = manifest.read_text().splitlines()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        # The 7.1 headers omit the dependent type keyword required by Clang.
        header = Path("tools/msvc71/Include/xstring").read_bytes()
        (root / "xstring").write_bytes(header.replace(b"(basic_string<_Elem, _Traits, _Alloc>::size_type)(-1)",
                                                     b"(typename basic_string<_Elem, _Traits, _Alloc>::size_type)(-1)"))

        def extract(source):
            text = Path(source).read_text("latin-1")
            if not data.INCLUDE.search(text):
                return 0, 0
            bodies, _ = data.included(source, text)
            own = rows[source]
            data.write(source, root, data.stub(source, text, own))
            probe = Probe(compile_probe(clang, root, source, root))
            files = data.full(source, text, own, probe, game, table=table, code=code)
            if bodies:
                data.write(source, root / "verify", files)
                obj = compile_probe(clang, root, source, root / "verify")
                check_initializers(obj, bodies, addresses, game)
            data.write(source, directory, arm_literals(files, own))
            return len(bodies), len(own)

        with ThreadPoolExecutor(4) as pool:
            results = list(pool.map(extract, sources))
    bodies, macros = map(sum, zip(*results))
    print(f"Verified {bodies} Xbox initializers and extracted {macros} macros")
    (directory / "tables.stamp").touch()


if __name__ == "__main__":
    generate(sys.argv[1], *map(Path, sys.argv[2:5]))
