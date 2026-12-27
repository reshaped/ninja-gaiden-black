# Toolchain

[Build](#build) · [Sources](#sources) · [Disc data](#data-from-the-game) · [Verification](#verification) · [Compiler](#the-compiler) · [Original addresses](#original-addresses)

## Build

The matching build uses Visual C++ 7.1 to rebuild the North American
Xbox release. Start with `default.xbe` from your disc.

```sh
make setup XBE=/path/to/default.xbe
make -j8
```

The build runs Microsoft LINK once with link-time code generation
(`/LTCG`). LINK produces a Windows-format executable (PE) and a map.
The image builder converts `build/default.exe` to the Xbox executable,
`build/default.xbe`. The map is in `build/default.map`.

The build checks that the 256-byte RSA signature is blank and every
other byte matches the disc, including the PE size and checksum in the
XBE header. The [verification report](#reading-a-report) is in
`build/verify.txt`.

Three other commands build the game in separate directories.

| Command | Xbox executable | What it checks |
|---|---|---|
| [`make compare`](#free-addresses) | `build/compare/default.xbe` | Links in `splits.txt` order and compares functions, data and references. Addresses can change. |
| [`make exact`](#compiler-listings) | `build/exact/default.xbe` | Also checks reference targets by name where the compiler's listings identify them. |
| [`make check`](#the-stub-build) | `build/check/default.xbe` | Builds without the game and checks the linked code and data against recorded hashes. |

## Sources

We reconstructed the game in `src/` and the libraries linked into the
North American `default.xbe` in `sdk/`. Those include the Xbox SDK
libraries, the C and C++ runtimes, and CRI's ADX and Sofdec. The Xbox
kernel runs on the console. The build links to it through the imports
listed in `sdk/xboxkrnl/xboxkrnl.def`.

The executable gives us the addresses of the code and data. We used
those addresses to reconstruct the layout. The original project files
and exact compiler settings are unknown.

## Data from the game

The AI interpreter in [`decision.cpp`](src/ai/decision.cpp) uses a table
of command lengths to find the next command. The source declares the
table and includes an initializer generated from the disc.

```cpp
unsigned char decision_command_lengths[DECISION_COMMANDS] = {
#include "ai/decision/decision_command_lengths.inc"
};
```

The build first compiles each C and C++ source with placeholder data
and `/GL- /Z7`. The resulting object, a **probe**, records types and
references before whole-program optimization.

[`tools/data.py`](tools/data.py) gets the table's type from the probe
and its address, `0x0041d080`, from [`symbols.txt`](config/symbols.txt).
It reads the values from your copy of the game and writes
`build/gen/src/ai/decision/decision_command_lengths.inc`.

The generator writes pointers as symbol references, numbers as typed
literals and text as strings. Assembly uses public labels in `text.inc`
and macros in `values.inc`.

An import must fit in one section without crossing the next symbol
or any [code range](config/layout.txt). The generator rejects unresolved
pointers and nonzero padding. Only [`ep_commands`](sdk/dsound/ep_dsp.cpp)
extends beyond stored data. The loader zero-fills its last five 32-bit
words at the end of `DOLBY`.

### What comes from the disc

The build reads only `orig/default.xbe` from your disc. Keep that file
and the contents of `build/` private.

| Input | Where the build finds it |
|---|---|
| Typed tables and arrays, including [GPU programs](src/shadow/buffer.cpp) and [audio DSP programs](sdk/dsound/ep_dsp.cpp) | Source declarations and [`symbols.txt`](config/symbols.txt) |
| Strings and numbers used in code or initializers | [`data.txt`](config/data.txt) lists the source, macro, address, length and type |
| Title, IDs, keys, timestamps, paths, PDB identity and logo | [`xbe.toml`](config/xbe.toml) gives file offsets and lengths |
| Title and save images, library function table and names of the three added sections | [`xbe.toml`](config/xbe.toml). The image builder rewrites the function addresses in `.XTLID`. |
| [Supplemental data](#supplemental-data) for placement | [`layout.txt`](config/layout.txt) gives ranges and pointer locations |
| Kernel import order | The thunk table at the start of `.rdata`. Every ordinal must match an export in [`xboxkrnl.def`](sdk/xboxkrnl/xboxkrnl.def). |
| Floating-point symbol names | [`reals.txt`](config/reals.txt) gives addresses and widths. The build derives the names locally. |

Keep flags, limits, game rules and runtime constants in the source.
[Import](CONTRIBUTING.md#data-from-the-game) game content, including
text, artwork, sound and stored asset tables, even in local arrays.

The comparison shows that the bytes match. It can't show where a byte
came from. Of the 4,534,516 stored section bytes, 546,902 are values the
build reads from the disc.

| Bytes | Read as |
|---:|---|
| 408,485 | 2,476 typed tables and arrays |
| 110,928 | 6,412 strings |
| 11,258 | 3,428 numbers |
| 96 | One table of words in an assembly source |
| 891 | [Supplemental data](#supplemental-data), with the time, identifier and path in the debug records |
| 15,244 | Title image, save image and `.XTLID` without its addresses |

The same ranges contain another 6,400 bytes of addresses. The build
uses the original addresses to identify the symbols. LINK writes 5,500
bytes of addresses and the image builder writes the remaining 900 in
`.XTLID`. The 584-byte kernel import table takes its order from the
disc and its ordinals from [`xboxkrnl.def`](sdk/xboxkrnl/xboxkrnl.def).
The build also uses disc values to name and place 1,400 floating-point
constants. The compiler supplies their 5,940 bytes.

The 2,808-byte header has 1,235 bytes copied from the disc and the blank
signature. The rest follows from the settings in [`xbe.toml`](config/xbe.toml)
and the layout of the image. Everything else in the file comes from
compiling, assembling and linking the source here.

### What may stay in the source

- Constants that the original compiled into its code, such as a speed, a
  color or a position passed to a function. `OTHER_TITLE_ID` in
  [`save_file.h`](src/save/save_file.h) is one. The game's own title ID and
  the rest of the header come through [`xbe.toml`](config/xbe.toml).
- The original developers' identifiers, used as C names.
- Event, stage, map and file IDs, along with routes written for tests.
- Tables from a public standard, such as the ADPCM steps.

Read positions, strings and tables from the disc at build time or in
the test that needs them. [`config/leaks.txt`](config/leaks.txt) lists
the exceptions to the [pre-push check](CONTRIBUTING.md#data-from-the-game)
and the reason for each.

### Supplemental data

[`config/layout.txt`](config/layout.txt) lists 29 ranges totaling 944 bytes
in `.rdata` and `.data` outside the named definitions. These include
library version records, constants, initialized data and two debug
records.

The build uses 27 ranges as data. LINK resolves the five pointers marked
in the table. [`tools/linkdata.py`](tools/linkdata.py) rebuilds the other
two, the debug directory and CodeView record, from the link timestamp,
PDB identifier and path. LINK fills in the offsets.

### The stub build

```sh
make -j8 check
```

The stub build uses zeros and placeholder strings of the original
lengths. Constant folding and string operations can generate different
instructions, so the stub build has its own baseline.

[`tools/record.py`](tools/record.py) groups symbols by the ranges in
[`splits.txt`](config/splits.txt). It computes a SHA-256 digest per source
from `build/check/default.exe` and `build/check/default.map`. It clears
each linker field and hashes the target name and offset separately.
An absent symbol contributes its name and a marker. The placeholder XBE
isn't part of the digest.

The stub link can drop an entire function. For example, the map has no
entry for [`XOpenSoundtrackSong`](sdk/xapi/soundtrack.c), the only function
in its file. The build checks its definition, size and external calls in
the object before accepting that file's digest. Any other source with
assigned ranges must have at least one symbol in the map.

`make check` compares these digests with [`config/stub.txt`](config/stub.txt).
Every source with an assigned range needs a record. Eight other inputs
participate in the build without one. `make record` updates the baseline
only after [`make compare`](#free-addresses) passes for every name.
Review the changes to `config/stub.txt` and rerun `make check`. Never
edit the digests by hand.

[CI](.github/workflows/check.yml) has no disc. It runs `make test`,
`make lint` and `make check`. A passing run shows that each source with
an assigned range still compiles to the recorded placeholder code and
references. It places nothing at an original address and compares no
byte with the disc. Only a build with your copy of the game does that.

## Verification

Every build with the game compares its XBE with `orig/default.xbe`.
[`tools/verify.py`](tools/verify.py) checks every name with an original
address in [`symbols.txt`](config/symbols.txt).

- **Bytes outside fixups** must match. A function ends at the next symbol or the end of its code range, excluding trailing `int3` padding. For data, the verifier uses type information, symbol names and section boundaries.
- **References** must resolve to the same targets. A pointer into an array must keep its offset. For unnamed targets, [`tools/compare.py`](tools/compare.py) compares the bytes and checks that references agree on the mapping.
- **Placement** must preserve the section, shared addresses and offsets inside larger objects. The verifier also checks the intervening padding in the original.
- **Names** come from the link map. For a missing static, a reference locates its storage and the [compiler listing](#compiler-listings) names the operand. Without listings, the verifier accepts any matching static in the referring function's probe. That means `make compare` alone can't distinguish two statics in one function. For strings in [`data.txt`](config/data.txt), the verifier checks the bytes at the referenced address.

`make` also requires the addresses in its link map to be the original
ones and compares [the whole file](#what-the-checks-establish).

### Free addresses

```sh
make -j8 compare
```

`make compare` links the sources as written, in
[`splits.txt`](config/splits.txt) order, and writes
`build/compare/default.xbe`. Functions and data can move in this build.
For example, the original starts with `floats4_set` and this link starts
with `floats3_copy`. The rules above apply to each name wherever it lands.

The order of a link can change the [instructions it generates](#what-a-source-depends-on),
so a pass here doesn't show that `make` passes.

### Compiler listings

```sh
make -j8 exact
```

A pointer one past the end of an array can equal a pointer to the start
of the next array. The link map gives the address. A compiler listing
can tell you which array the source used.

`/FAc` asks Visual C++ for machine code and assembly side by side.
With `/GL`, the compiler writes each listing at link time, beside the
object in `build/exact/obj/` with a `.cod` suffix. The
[listing reader](tools/listing.py) checks the symbol and signed offset
against the linked target. A duplicate literal needs a matching `use`
entry in `layout.txt` and identical bytes. `make` asks for the same
listings beside its own objects and runs the same checks.

Both the C++ library and the game emit a copy of `std::string::_Copy`.
The four bytes at offset `+0x6` serve different purposes in each.

| Object | Instruction at `+0x5` | Operand at `+0x6` |
|---|---|---|
| [`string.cpp.obj`](sdk/libcpmt/string.cpp) | `call __EH_prolog` | Relative displacement to the helper |
| [`draw_list.cpp.obj`](src/ui/draw_list.cpp) | `push __ehhandler$…` | Address of the exception handler |

`build/exact/default.map` identifies `draw_list.cpp.obj` as the copy
LINK kept. The listing reader uses that definition, including its
exception handlers. Conflicting candidates fail the build.

In the reference build, the listings named 162,947 of 163,289 code
fields. The other 342 used the ordinary reference checks. The verifier
reports these by source and rejects unclassified omissions.

| Source | Fields |
|---|---:|
| Assembly | 193 |
| Kernel import stubs | 15 |
| Static initializers with ambiguous local names | 134 |

### Reading a report

[`tools/report.py`](tools/report.py) saves the last successful comparison
in `verify.txt` beside the XBE. A failed comparison writes
`verify.failed.txt` in the same directory.

```sh
grep -E '^(DIFFER|ABSENT)' build/verify.failed.txt
```

`MATCH` means the check passed. `ABSENT` means the verifier couldn't find
the object. `DIFFER` gives the first disagreement for that entry.

For an instruction offset, find the function's `PROC` line in the
listing of the same build. `make` leaves the listing for
[`box_nearest.cpp`](src/collision/box_nearest.cpp) in
`build/direct/obj/src/collision/box_nearest.cpp.obj.cod`, and `make exact`
under `build/exact/obj/`. `make compare` writes none. Look for the
instruction containing the offset. In the [example above](#compiler-listings),
a difference at `+0x6` belongs to the instruction at `+0x5`.

The total includes symbols, strings outside named data, locations
identified through references and the three sections the image builder
adds. A listing can identify a single array behind several loads that
look like separate variables. `make compare` checks the loads too, but
its report total can differ.

### Accounting

The [README](README.md) counts each byte of the 16 loaded sections once.
Of the 4,534,516 bytes stored on disc, 3,835,090 belong to named function
bodies. The remaining 699,426 include unnamed code, data and padding.
The Xbox loader fills another 9,841,208 bytes with zeros. The build checks the [header](#what-the-checks-establish) and
the gaps between sections separately.

Run `make progress` for the [breakdown by library](tools/progress.py).
It measures function bodies in the link of [`make compare`](#free-addresses),
which places nothing. This
keeps the final byte of both `XONLINE` and `PSFD00` in the padding count.
Each section ends with a zero just beyond its [code range](config/layout.txt).

The 17,101 names with original
addresses in [`symbols.txt`](config/symbols.txt) occupy 16,988 distinct
addresses. Every alias must match.

An address outside the ranges in [`splits.txt`](config/splits.txt) still
goes through verification. It has no owner for the per-source stub digest.
These addresses include shared inline functions, pooled constants and
a few definitions whose ranges haven't been assigned, such as
[`game_over_notice`](src/map/end.cpp).

The [code ranges](config/layout.txt) include 10,417 named functions,
counting assembly routines and kernel import stubs. Two other names in
those ranges are assembly labels,
[`except_handler3_signature`](sdk/libcmt/seh/except_handler3.asm) and
[`trans_return_top`](sdk/libcmt/math/trandisp.asm). They count among the
6,571 other addresses. A section name alone can't identify code.
DirectSound's [`adpcm_steps`](sdk/dsound/memory.cpp) shares `DSOUND`
with the library's instructions.

## The compiler

The executable identifies the Xbox libraries as SDK build 5849.
The build uses the compiler from Visual Studio .NET 2003,
Visual C++ 7.1 (`cl.exe` 13.10.3077, `link.exe` and `ml.exe` 7.10.3077).
Make and CMake download the same OmniBlade archive as
[decomp.me's compiler recipe](https://github.com/decompme/compilers/blob/112dc06f9087d880e5bc74f9dfd3c061c1bd87ce/platforms/win32/msvc7.1/Dockerfile#L8).
Despite the name `msvc7.0.tar.gz`, it contains version 7.1. Both builds
verify the download against [`tools/SHA256SUMS`](tools/SHA256SUMS) before
unpacking it into `tools/msvc71/`. The Mac build uses only the headers.

Keep the compiler archive, headers and binaries out of Git and release assets.

### Running it

[wibo](https://github.com/decompals/wibo) runs the Windows tools on Linux.
The [Makefile](Makefile) pins a revision that implements the linker's
`lstrcmpiA` import. Building wibo requires CMake, Ninja, a C++ compiler,
Python with `venv` and Git. Use a path without spaces for liburing's
configure script. If CMake fails, check `build/wibo/cmake.log`.

On Ubuntu 24.04, install `lld` and run `export LDFLAGS=-fuse-ld=lld`
before the first build. The default linker on that release rejects
wibo's `--image-base` option.

Set `MSVC` to use an existing installation with `Bin/` and `Include/`.
Set `WIBO` to use a local executable. Either option works on its own.

```sh
make -j8 MSVC=/path/to/msvc71 WIBO=/path/to/wibo
```

For the Mac build, put your local installation at `tools/msvc71/`
before running CMake. CMake skips the download if it finds
`tools/msvc71/Include/xstring`.

[`tools/wibo.py`](tools/wibo.py) retries up to twice after a signal or
timeout. The default timeout is 600 seconds. `HUNG=0` disables it.
The link step of `make exact` always runs without a timeout.

LINK keeps one file open per object. [`tools/link.py`](tools/link.py)
raises the soft file limit to the hard limit. If that still falls short,
check `ulimit -Hn`.

Debug information affects [symbol numbering](#names-and-numbers).
`/Z7` keeps it in the objects. The `/Zi` program database server stalls
under wibo, as does LINK with the original `/DEBUG` and `/RELEASE`
options. The image builder computes the release checksum. The build rebuilds
the original debug records. The optional
[Wine build](#debug-link-under-wine) writes a new PDB.

### Compiler options

With `/GL`, the compiler generates machine code at link time and can
inline calls across files. With `/GL-`, it generates machine code when
it compiles each file.

[`config/compilers.mk`](config/compilers.mk) sets the options for each source.
Each source inherits the nearest directory's settings unless it has
its own `PATH := OPTIONS` entry. [`make`](#original-addresses) compiles
its two generated online-data files with `/GL- /O2`. A line such as
`src/ai/decision_codes.cpp.warnings := C4700` permits that diagnostic
in that file. Other compiler warnings fail the build.

| Sources | Usual options | Selected exceptions |
|---|---|---|
| Game | `/GL /O2 /arch:SSE /GS` | 24 files omit `/GS`, [because our source differs with it](#stack-frames). Some files add `/GX`, `/Ob1` or `/Op`. [`vector_matrix.cpp`](src/math/vector_matrix.cpp) and [`matrix_product.cpp`](src/math/matrix_product.cpp) use `/O1` without `/arch:SSE`. Their three functions follow one another with no padding. |
| Direct3D | `/GL /O2` | About a third use `/arch:SSE`. Some use `/Ob1`, `/Oy-`, `/O1` or `/O1 /Oi`. |
| XGraphics | `/GL /O1 /Ob1` | `texture.cpp` omits `/Ob1`. |
| D3DX | `/GL- /O1` | |
| DirectSound, XAPI, XOnline, XNet, XPP | `/GL- /O1 /Oi /Gz` | [`sdk/xnet/link.c`](sdk/xnet/link.c) omits `/Oi /Gz`. |
| C runtime | `/GL- /O1` | Includes assembly. `qsort.c` uses `/O2` and `vector_constructor_iterator.cpp` uses `/GL /O2 /arch:SSE`. |
| C++ library | `/GL- /O1 /Oi /GX` | |
| CRI ADX and Sofdec | `/GL- /O2` | Sofdec's `sfd/` adds `/Ob1`, except in four files. Seven other Sofdec files use it too. |

### The link

[`tools/compile.py`](tools/compile.py) compiles and assembles each
source. [`tools/link.py`](tools/link.py) runs LINK with the options below
and writes the PE and its map. For `make`,
[`tools/direct.py`](tools/direct.py) chooses the inputs and adds
[`/ORDER`](#function-order). For `make compare`, the objects go in
[`splits.txt`](config/splits.txt) order, followed by the import library.
The entry point is XAPI's [`mainCRTStartup`](sdk/xapi/startup.c).

```text
/LTCG /NODEFAULTLIB /SUBSYSTEM:XBOX /ENTRY:mainCRTStartup /OPT:REF /OPT:ICF /MAPINFO:FIXUPS
```

`/OPT:REF` removes unused code after code generation. Even a discarded
function can affect the [call graph](#cycles-in-the-call-graph).
`/OPT:ICF` folds identical functions into one body. Each name keeps
its own row at that address in `symbols.txt`. `/MAPINFO:FIXUPS` records
the fields LINK fills in so the verifier can follow references.

Several libraries put code and data in a section of their own. For
example, [DirectSound](sdk/dsound/section.h) uses `code_seg`, `const_seg`,
`data_seg` and `bss_seg` pragmas, then `#pragma comment(linker, ...)` to
merge them into `DSOUND`.

### The executable

[`tools/imagebld.py`](tools/imagebld.py) moves the first PE section to the
page after the Xbox headers and adjusts addresses using the relocations.
It drops discardable sections and stores each remaining section through
its last nonzero word. It records the SHA-1 of each section's size and
bytes, adds the title and save images and updates `.XTLID`, the table of
library functions. [`config/xbe.toml`](config/xbe.toml) describes the
header, certificate, library versions and [disc inputs](#what-comes-from-the-disc).
The 256-byte signature stays blank.

## What a source depends on

A change in one file can affect code in another, even when neither
calls the other. The explanations below are inferences from changing
one input at a time and comparing Visual C++ 7.1's output for this game.

### Names and numbers

The code generator numbers globals in groups as it reads each object.
An external name's spelling can affect its position in a group.
The register allocator groups addresses by symbol number modulo 64.
Renumbering a symbol can break a tie between two register assignments.

Linking [`draw_queue.cpp`](src/render/draw_queue.cpp) before
`pass_states_pool.cpp` and `alpha_fade.cpp` renumbers `draw_queue_nodes`
and changes which register [`trail_haze_queue`](src/effect/trail_draw.cpp)
uses.

The compiler also numbers locals, parameters and temporaries. These
numbers can decide which operand of a sum or product comes first.

<details>
<summary>Inspect the compiler listing</summary>

After [setting up your copy of the game](README.md#build), build the
listings and look for the draw queue inside `trail_haze_queue`.

```sh
make -j8 exact
sed -n '/^?trail_haze_queue.* PROC NEAR/,/^?trail_haze_queue.* ENDP/p' \
    build/exact/obj/src/effect/trail_draw.cpp.obj.cod | grep draw_queue_nodes
```

Visual C++ inlined part of [`draw_queue_node_add`](src/render/draw_queue.cpp)
into `trail_haze_queue`. The `sub` instruction subtracts the address of
`draw_queue_nodes` from `ecx`.

</details>

### Order

Keep [`splits.txt`](config/splits.txt) in link order. Sorting by the
original addresses changes the order of the objects. Moving includes,
declarations or definitions can change the call graph, symbol numbers,
constant pool and data layout.

The first input is a `/GL` object. Putting a native object first changes
which small functions with a single caller the compiler inlines.

Without `/ORDER`, LINK keeps the functions of each object together, in
link order. A `/GL` object's functions follow the order of their
definitions. An out-of-line copy of a header's inline function goes to
the first object that uses it, ahead of that object's own functions.

### Inlining

The compiler estimates the cost of a call from the callee's size, the
savings from its arguments and the expected frequency of the call.
It weights an `if` body by half and a loop body several times over.
Moving a call across a test can change the decision. The inlining
threshold depends on program size. We observed 69 for this game.

`/Ob1` restricts which functions may be inlined. A `static inline`
helper in a header can add a separate copy to the calculation for
every object.

### Calls and registers

With `/GL`, the compiler tracks which registers a callee preserves and
which globals it reads or writes. A caller can keep values in preserved
registers. A store through a pointer can force it to reload anything
the pointer could reach.

Indirect calls and calls into separately compiled objects lose that
information. An out-of-line copy of an `inline` function can also lose
register information.

A function reached only by direct calls can take up to four arguments
in registers. The compiler chooses them after laying out the body.
Parameter order, types, widths and assignments matter. A caller that
aligns its own frame can leave fewer registers available. Taking the
function's address or calling it from a separately compiled file can
force its declared calling convention.

### Cycles in the call graph

The compiler visits each function's callees, starting with the last
object. When it revisits a function before generating its body, that
function keeps its declared convention. Other functions in the cycle
can take arguments in registers. Object, declaration and definition
order decide which function the walk revisits.

The walk includes functions LINK will discard. A stand-in for a discarded
caller carries an [`@hack link`](TAGS.md) tag and an `ours NAME` row in
`symbols.txt`. It has no original address.

### Passes

The compiler generates the program in passes. Each pass goes through
the objects from last to first. It generates a function once every
function it calls has been generated. A caller in an earlier object can
follow its callee in the same pass. A caller in a later object waits
for the next pass. A call that leaves no code still counts.

Within an object, a pass takes the functions written in that file from
last to first. The listing of an object prints its functions in the
order they were generated. LINK lays out the game's
[exception records](#function-order) in that order too.

### Data layout

The compiler lays out initialized data in link order, then in definition
order. For zero-filled data it orders uninitialized variables by name
and explicit zero initializers by definition. It handles startup
constructors and function statics separately. In `.rdata`, `.data` and
`.bss`, data from separately compiled objects comes before data from
`/GL` objects. LINK places C common symbols last, starting with the one
it read last.
Writing `= 0`, adding `const` or switching between C and C++ can move
a variable.

### Named constants

The code generator keeps one address for each floating-point value. The
first use it compiles decides which. A `const float` variable read by
name offers its own storage. A literal makes a `__real@` constant in the
shared pool. Every later use of that value takes the address already
chosen, in any object, whether the source wrote the name or the number.

The variable keeps its place among its file's tables either way. In
[`attachments.cpp`](src/object/attachments.cpp), `span_drop` and
`stretch_pivot` hold values that no earlier code used, so the whole game
reads them there. The other five repeat pooled values and nothing reads
them.

The disc shows where each constant lies and which code reads it. It
can't show how the source declared it. `extern` is our spelling.

The game keeps 15 more constants and 396 bytes of
[supplemental data](#supplemental-data) between its tables. The build
places those by address, without a name in the source.

### Stack frames

Size, frequency of use and lifetime determine how locals share stack
slots. Declaration order and duplicated branches can change the layout.
Under `/GS`, a local containing a `char` array can cause the compiler
to add a stack cookie. Check the field types when a change introduces
one. The game builds with `/GS`, because the original has cookies in 243
of its functions. With `/GS` on every file, functions in 24 more files
differ from the original, so [`compilers.mk`](config/compilers.mk) leaves
it out there. That is a gap in our source. It doesn't show that the
original compiled those files without `/GS`.

The compiler weighs functions with `double` locals or parameters along
with their callees. The first function above the threshold aligns its
frame to eight bytes. Its callees preserve that alignment across their
own calls. A `double` in a helper can affect frames on either side of
the call.

### x87 and SSE

With `/arch:SSE`, a nearby operation that uses the x87 stack can turn
a `mulss` into an `fmul`. Examples include passing or returning a float,
converting to `double` and calling `sin` or `sqrt`. The spelling of a call
to `cos` can affect the surrounding code even when the call itself
compiles to the same instruction.

### Control flow and barriers

The compiler lays out blocks by control flow and joins common tails.
Multiple returns, combined tests and the branch that falls through can
change the result. An `int` counter can allow unrolling where a narrow
counter or a `!=` termination test leaves the loop intact.

An `__asm` block keeps surrounding instructions from moving through it.
The compiler puts variables named in the block in memory, which can make
a caller spill and reload a pointer. `volatile`, `__try` and a local whose
address escapes can also hold loads and stores in place. A barrier kept
only for code generation carries an [`@hack redundant`](TAGS.md) tag.

## Original addresses

```sh
make -j8
cmp -n 4 orig/default.xbe build/default.xbe
cmp -i 260 orig/default.xbe build/default.xbe
```

`make` needs one successful run of Microsoft LINK, with
`/LTCG`. Before it, Make compiles a [probe](#data-from-the-game) of each
source, the [source copies](#data-placement) and the generated objects.
LINK writes [`build/default.exe`](#the-executable), a PE of 16
sections, and a map. The objects, their listings and the source copies
stay under `build/direct/`.

The Xbox image builder makes the XBE from that PE. It drops `.tls`, `INIT`
and `.reloc` and adds the change of load address to each of the 130,608
relocated words in the other 13 sections. No other loaded byte changes,
so no function or variable moves independently after the link. It then
appends the title image, the save image and `.XTLID` from the disc, fills
in the 225 addresses in `.XTLID`, stores each section through its last
nonzero word and writes the header, with a SHA-1 for each section.

### What the checks establish

The two `cmp` commands compare the four-byte `XBEH` magic and everything
after the signature. The build also checks that the signature contains
256 zero bytes and all 16 sections match in memory. It makes the XBE
again from the PE and requires the saved file to equal it. Run
`python3 tools/direct.py check` to repeat the address, section and file
checks without rebuilding. It doesn't rerun the comparison of functions,
data and references behind `build/verify.txt`.

The sections contain 4,534,516 bytes on disk and 9,841,208 bytes of
zero-filled storage, **14,375,724 bytes** in all.

The map check covers 10,417 function addresses and 6,555 data addresses.
The map leaves out 15 rows of `symbols.txt`. Nine are statics defined inside
functions, such as [`online_state_before`](src/online/logon_screen.cpp), and
six are the compiler's guards for them. Their storage and every
reference to them still have to match, and the [compiler listing](#compiler-listings)
has to give the operand of such a reference the name in `symbols.txt`.
The row for an initialization guard takes the name of its function, or of
one of that function's statics, followed by `_guard`.
See `build/verify.txt` for the report. The build writes it after
the file check passes too.

### Matching the header

The XBE records the base address, size and checksum of the intermediate PE.
The [image builder](tools/imagebld.py) reads the first two from the linked
PE and computes the checksum with the original link time. We chose three
inputs to [LINK](tools/direct.py) to reproduce those values.

- **Base address.** The recorded base depends on where the first section
  starts in the PE. A [DOS stub](tools/linkdata.py) of 192 bytes, written by
  hand, puts it at relative virtual address `0x4a0`.
- **Size.** LINK reserves two bytes in `.reloc` for each absolute reference
  before it drops unused data. An unreferenced table of 12,778 pointers
  adds the missing 25,556 bytes. The table never reaches the game.
- **Checksum.** `/VERSION:1.4304` sets the PE image version. Those two
  numbers count toward the checksum. The Xbox image builder leaves the
  version behind.

Our own source moves the first number. A `static __forceinline` function
leaves a discarded copy behind, and LINK counts its references too. If
only the size and the checksum stop matching, look for a new one.

The original inputs are unknown, and other values give the same file. In a
second link experiment, one pointer fewer and `/VERSION:2.4305` produced a
different PE and the same unsigned XBE.

### Function order

[`tools/direct.py`](tools/direct.py) writes `build/direct/functions.ord`
from the symbol table and the decorated names in the compiler objects.
`/ORDER` places functions and shared constants. For native objects,
[`tools/coff.py`](tools/coff.py) gives LINK a public name for each contribution
it needs to place. The 15 kernel jumps each refer to a named import slot.

By the time LINK uses that list, the compiler has already
[chosen registers](#names-and-numbers) for `trail_haze_queue`. That
choice depends on the position of `draw_queue.cpp` and every
[named constant](#named-constants) the compiler read before it.

LINK cannot place private exception records by name. It lays them out
as the compiler's [passes](#passes) produce them and keeps one copy of
identical records. With plain sources `unlocks_from_other_title` comes
out last, after `list::sort`. The game has it before `list::_Incsize`.
The three `logic_error` functions share one record. LINK keeps the
first handler and a later table, which falls after the table of
`string::_Copy`.

[`tools/segments.py`](tools/segments.py) makes three edits. A call that
never runs holds `string::_Copy` back one pass. Another makes both
copies of `list::_Incsize` wait for `unlocks_from_other_title`. A private
copy of `xstring` gives the copy constructor's call to `assign` a second
name, so the `logic_error` constructors no longer wait for `_Copy`. LINK
resolves both names to the same function. The verifier checks both
addresses.

### Data placement

The build writes its source copies under `build/direct/source/`.
It leaves the checkout and the installed compiler headers alone.

- **Globals.** The build groups definitions into subsections named by
  address. LINK sorts the subsections. [`sections.asm`](config/sections.asm)
  sets the section order and includes the generated storage declarations.
- **Shorts.** Visual C++ can read four bytes for a two-byte global. Three
  shorts share a subsection with the variable just before them. Six
  others have a second label for the reads that need a 16-bit load. Each
  label must resolve to the address of its C definition.
- **Constants.** [`tools/readonly.py`](tools/readonly.py) gets the compiler’s
  literal names from the sources, [`data.txt`](config/data.txt) and
  [`reals.txt`](config/reals.txt). For the 15 floating-point constants and
  one empty string that still sit unnamed among the early tables, it takes
  the values from the compiler’s `/GL-` probe objects. The sources define
  the [others](#named-constants). The two path builders use a
  separate copy of the empty string.
- **Library data.** [`tools/sdkorder.py`](tools/sdkorder.py) orders the native
  SDK tables and the four C++ type descriptors.

### Debug link under Wine

```sh
make -j8 WINE=wine
```

Use this variant if you need a PDB. It requires 32-bit Wine for LINK.
Give `WINE` on the command line. The build ignores one in the environment.
Compilation and assembly still use wibo. LINK runs with
`/DEBUG /RELEASE /INCREMENTAL:NO` and writes a new PDB under
`build/wine/drive_c/` at the path recorded on the disc.

This debug build differs from retail and takes the place of
`build/default.xbe`. LINK puts its debug directory at
`0x415ea0`. A scope table and two messages take its old space. The
checker accounts for the new debug records and the three references
that move with those objects. Run `make` again for the matching XBE.

## Configuration files

[`tools/config.py`](tools/config.py) reads most of the files in [`config/`](config/).

| File | Contents |
|---|---|
| [`symbols.txt`](config/symbols.txt) | `ADDRESS NAME` in original address order, then `ours NAME` for symbols specific to the reconstruction |
| [`splits.txt`](config/splits.txt) | Sources in link order with their original ranges as `SECTION START END`, excluding the end |
| [`data.txt`](config/data.txt) | String and numeric imports by source, macro, address, length and optional kind |
| [`reals.txt`](config/reals.txt) | Addresses and widths of floating-point constants |
| [`layout.txt`](config/layout.txt) | Section boundaries, code ranges, [supplemental data](#supplemental-data), literal choices and the places of unnamed blocks |
| [`sections.asm`](config/sections.asm) | Section order, alignment and reserved space |
| [`compilers.mk`](config/compilers.mk) | Compiler options and permitted warnings by directory or file |
| [`xbe.toml`](config/xbe.toml) | Xbox image settings and disc offsets |
| [`stub.txt`](config/stub.txt) | Per-source digests written by `make record` |

The build reads three kinds of row in `layout.txt`: `code` for the
[code ranges](#accounting), `data` for the [supplemental data](#supplemental-data)
and `codeview` for the debug record. A `use` row lets the
[listing checks](#compiler-listings) accept a second copy of a literal.
The Mac port's [layout check](native/tools/layout.py) reads the `section`
rows. The `local` and `pool` rows record where the `make exact` build puts
unnamed blocks such as exception handlers, startup functions and literal
pools. After an edit moves such blocks, run `make placements` to update
those addresses and check that the original addresses beside them stayed
fixed. No build reads the `local`, `pool`, `literal`, `vtable` or `prefer`
rows, so none fails when they are stale.

To add a source, enter its ranges in `splits.txt` in [link order](#order)
and name each function and variable in `symbols.txt`. The file inherits its
directory’s compiler options unless `compilers.mk` overrides them.

## Lint

`make lint` checks [source conventions](CONTRIBUTING.md), [tags](TAGS.md),
include order, addresses and table consistency. It also runs clang-format
on C and C++ without rewriting the files.

Use `//` on every line of a C or C++ comment. Only a continued macro can
use `/* */` because a line comment would consume the rest of the macro.
Keep comments within 80 columns, start in lower case except for names
and instructions, and omit the final period.

`make test` runs the [tool tests](tests/) and compiles [gameplay helpers](tests/game.cpp) with the host C++ compiler when available.

## Reconstructing the original project

The executable doesn't tell us where the original source files began
and ended, so we group related functions by subject. The exact order
of names in each object and of uninitialized data within a group
remains unknown.

Two choices affect how the compiler sees calls. We use an inline
wrapper for [`mesh_queue`](src/render/mesh_queue.h) to match its
argument passing. For Direct3D's [call cycles](#cycles-in-the-call-graph),
stand-ins give the compiler the entry points it needs to reproduce
the visit order. The original callers didn't survive the link.
