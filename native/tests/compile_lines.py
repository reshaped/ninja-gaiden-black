"""Check how the recovered sources were compiled, and which source each object is made of.

Run it alone to try the check on lines that differ from a good one.
"""

from pathlib import Path
import re
import shlex

# The last setting wins only for options that control the same thing.
WORDS = {
    "-fwrapv": r"-f(no-)?(wrapv|trapv|strict-overflow)",
    "-ffp-contract=off": r"-ffp-contract=.*",
    "-fno-strict-aliasing": r"-f(no-)?strict-aliasing|-Ofast",
    "-UNDEBUG": r"-[DU]NDEBUG(=.*)?",
    "-DNGB_ARM64": r"-[DU]NGB_ARM64(=.*)?",
}
# Turning contraction back off does not restore signed zeros, NaNs or
# operation order. None of the world builds should request these modes.
# Any -ffp-model= sets the contraction as well, also the one named precise.
RELAXED = re.compile(r"-Ofast|-ffp-model=.*|-f(fast|associative|reciprocal)-math|"
                     r"-f(approx-func|unsafe-math-optimizations|finite-math-only|no-signed-zeros|"
                     r"no-honor-(nans|infinities))|-fdenormal-fp-math(-f32)?=(?!ieee$).*")
WORLD = {"source_world", "fixture_world", "disc_world", "fixture_sound"}
HEADERS = ("arm_random.h", "arm_clock.h", "arm_math.h")
# What a local that nothing sets reads as: zero in a Release build, and a NaN, a
# bad address or a large number in a Debug build.
FILL = "-ftrivial-auto-var-init="


def named(path):
    """A path as CMake spells it in the name of an object."""
    return str(path).replace(" ", "_")


def check_compiles(commands, repo):
    """Return the objects that these commands compile, and the source of each."""
    objects, recovered = {}, 0
    for line in commands.splitlines():
        if " -c " not in line or ".o " not in line:
            continue
        words = shlex.split(line)
        if "-c" not in words or "-o" not in words:
            continue
        output, written = (words[words.index(flag) + 1] for flag in ("-o", "-c"))
        if not output.endswith(".o"):
            continue
        source = Path(written).resolve()
        # An object of a source outside native/ carries the whole path.
        part, _, name = output[:-2].partition(".dir/")
        folder = repo / "native" / part.rpartition("CMakeFiles/")[0]
        inside = (folder / name.replace("__/", "../")).resolve()
        if named(source) != named(inside) and named(written) != "/" + name:
            raise SystemExit(f"{output} is made of {source}")
        if repo not in source.parents:
            raise SystemExit(f"{output} is made of a source outside of {repo}")
        objects[output] = str(source.relative_to(repo))
        if part.rpartition("CMakeFiles/")[2] in WORLD:
            included = {Path(arg).resolve() for option, arg in zip(words, words[1:]) if option == "-include"}
            for header in HEADERS:
                if repo / "native/platform" / header not in included:
                    raise SystemExit(f"{source} is missing the forced include of {header}")
        if source.relative_to(repo).parts[0] not in ("src", "sdk"):
            continue
        recovered += 1
        for word in words:
            if RELAXED.fullmatch(word):
                raise SystemExit(f"{source} requests relaxed arithmetic with {word}")
        for word, kind in WORDS.items():
            last = next((other for other in reversed(words) if re.fullmatch(kind, other)), None)
            if last != word:
                raise SystemExit(f"{source} is compiled with {last}, not {word}")
        level = next((other for other in reversed(words) if other.startswith("-O")), None)
        fill = FILL + ("pattern" if level == "-O0" else "zero")
        last = next((other for other in reversed(words) if other.startswith(FILL)), None)
        if last != fill:
            raise SystemExit(f"{source} is compiled at {level} with {last}, not {fill}")
    if not recovered:
        raise SystemExit("No command compiles a recovered source")
    return objects


def check_cases():
    repo = Path("/tree with a space")
    good = " ".join([*WORDS, FILL + "zero"])

    def line(words=good, source=repo / "src/system/task.cpp",
             output="CMakeFiles/a.dir/tree_with_a_space/src/system/task.cpp.o"):
        return f"c++ -O3 -DNDEBUG {words} -O2 -MF {output}.d -o {output} -c {shlex.quote(str(source))}"

    port = line("", repo / "native/metal/library.mm", "metal/CMakeFiles/b.dir/library.mm.o")
    test = line("", repo / "native/tests/pads.cpp", "metal/CMakeFiles/b.dir/__/tests/pads.cpp.o")
    if len(check_compiles("\n".join([line(), port, test, "ar qc a.a a.o"]), repo)) != 3:
        raise SystemExit("A good line was left out")
    wrong = {"no command": ""}
    includes = [f"-include {shlex.quote(str(repo / 'native/platform' / name))}" for name in HEADERS]
    world = line(f"{good} {' '.join(includes)}").replace("CMakeFiles/a.", "CMakeFiles/source_world.")
    check_compiles(world, repo)
    for header in includes:
        wrong[f"without {header}"] = world.replace(header, "")
    for option in ("-ffast-math", "-ffp-model=fast", "-fno-signed-zeros", "-ffinite-math-only",
                   "-funsafe-math-optimizations", "-freciprocal-math", "-fassociative-math",
                   "-fno-honor-nans", "-fno-honor-infinities", "-fapprox-func", "-Ofast",
                   "-ffp-model=aggressive", "-fdenormal-fp-math=positive-zero"):
        wrong[f"before contraction setting: {option}"] = line(f"{option} {good}")
    wrong["signed zeros at the end"] = line(f"{good} -fno-signed-zeros")
    for word in (*WORDS, FILL + "zero"):
        wrong[f"without {word}"] = line(good.replace(word, ""))
    for word in ("-fno-wrapv", "-ftrapv", "-fstrict-overflow", "-ffp-contract=fast", "-ffast-math",
                 "-ffp-model=fast", "-ffp-model=precise", "-Ofast", "-fstrict-aliasing", "-DNDEBUG", "-DNDEBUG=1",
                 "-UNGB_ARM64", FILL + "uninitialized", FILL + "pattern"):
        wrong[f"{word} at the end"] = line(f"{good} {word}")
    wrong["the fill of a Release build"] = line().replace(" -O2 ", " -O0 ")
    wrong["another tree"] = line(source="/other/src/system/task.cpp")
    wrong["another tree, named so"] = line(source="/other/src/system/task.cpp",
                                           output="CMakeFiles/a.dir/other/src/system/task.cpp.o")
    wrong["another source"] = line(source=repo / "src/system/task_hold.cpp")
    wrong["another source of the port"] = f"{line()}\n{port.replace('metal/library.mm', 'metal/renderer.mm')}"
    for name, commands in wrong.items():
        try:
            check_compiles(commands, repo)
        except SystemExit as error:
            print(f"{name}: {error}")
        else:
            raise SystemExit(f"Passed {name}")


if __name__ == "__main__":
    check_cases()
