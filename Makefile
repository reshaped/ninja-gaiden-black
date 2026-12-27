# Run make help for targets and options.

.DEFAULT_GOAL := all
.SECONDEXPANSION:
# Skip implicit rule searches for the thousands of headers in .d files.
MAKEFLAGS += -r
# LINK writes the executable and map together. Grouped targets need make 4.3.
ifeq ($(filter grouped-target,$(.FEATURES)),)
$(error the build needs GNU make 4.3 or later, and this is $(MAKE_VERSION))
endif
# Limit the load if make -j has no job count.
ifeq ($(filter -j,$(MAKEFLAGS)),-j)
MAKEFLAGS += -l$(shell nproc)
endif

## MSVC=dir: use this Visual C++ 7.1, its Bin/ and Include/, instead of downloading one
MSVC ?= tools/msvc71
## WIBO=path: use this wibo instead of building one
WIBO ?= tools/wibo
## CLANG_FORMAT=path: use this clang-format 22.1.8 instead of installing one
CLANG_FORMAT ?= tools/llvm/bin/clang-format
## WINE=path: link the default build with Wine and /DEBUG /RELEASE, from the command line only
# Wine's own tools export WINE, and that link is not compared with the whole file.
ifneq ($(origin WINE),command line)
override WINE :=
endif
## HUNG=secs: timeout for wibo (default 600, 0 disables it)
HUNG ?= 600
## SOURCE=path: file to compile with make source
## XBE=path: path to default.xbe on your disc
## V=1: show commands and allowed compiler warnings
Q := $(if $(filter-out 0,$(V)),,@)
export MSVC WIBO HUNG V
# Python's bytecode for tools/ goes under build/, not beside the tools
export PYTHONPYCACHEPREFIX := build/pycache
PYTHON := python3

# Catch typos and overrides the build cannot track.
override UNLISTED := $(filter-out MSVC WIBO WINE CLANG_FORMAT HUNG SOURCE XBE V,$(foreach v,$(.VARIABLES),$(if \
	$(filter command line,$(origin $v)),$v)))
ifneq ($(UNLISTED),)
$(error $(UNLISTED): unknown setting. See make help)
endif

GOALS := $(or $(MAKECMDGOALS),all)
# The default build is behind all and behind any file named as a goal.
DEFAULT := $(filter-out check compare record exact placements source progress lint format test setup clean help,$(GOALS))
# Only compilation needs a toolchain.
READING := $(filter-out clean help setup test,$(GOALS))
COMPILING := $(filter-out format lint,$(READING))
ifneq ($(filter-out clean help,$(GOALS)),)
ifneq ($(shell $(PYTHON) -c 'import sys; print(sys.version_info >= (3, 11))'),True)
$(error the tools need Python 3.11 or later as python3)
endif
endif
# Check for the disc file before downloading the toolchain.
ifneq ($(filter all compare progress record exact placements,$(GOALS)),)
ifeq ($(wildcard orig/default.xbe),)
$(error Missing orig/default.xbe. Run make setup XBE=path/to/default.xbe or make check without a disc)
endif
endif

ifneq ($(READING),)
# Every source, in link order
SOURCES := $(shell awk '/^[^ \t#]/ { print $$1 }' config/splits.txt)
ifneq ($(.SHELLSTATUS),0)
$(error config/splits.txt: not read)
endif
C_SOURCES := $(filter %.c %.cpp,$(SOURCES))
FOUND := $(if $(wildcard src sdk),$(shell find $(addsuffix /,$(wildcard src sdk)) -name '*.c' -o -name '*.cpp' -o -name '*.asm' -o -name '*.def'))
UNSPLIT := $(filter-out $(SOURCES),$(FOUND))
ifneq ($(UNSPLIT),)
$(error $(firstword $(UNSPLIT)): config/splits.txt doesn't list it, and $(words $(UNSPLIT)) more)
endif
FORMATTED := $(if $(wildcard src sdk),$(shell find $(addsuffix /,$(wildcard src sdk)) -name '*.c' -o -name '*.cpp' -o -name '*.h'))
endif

ifneq ($(COMPILING),)
include config/compilers.mk
# Inherit options from the nearest directory in compilers.mk.
options = $(if $(filter-out undefined,$(origin $1)),$($1),$(if $(filter-out .,$(patsubst %/,%,$(dir $1))),$(call \
	options,$(patsubst %/,%,$(dir $1))),$(error config/compilers.mk gives $1 no options)))
# Compile each C and C++ source with placeholder data and /Z7. These probes
# give the generator type information and the verifier a list of references.
# MASM emits no .d file, so its objects depend on the generator stamp.
GENERATING := $(shell grep -lE '^[[:blank:]]*\#[[:blank:]]*include[[:blank:]]*"[^"]+/[A-Za-z0-9_]+\.inc"' $(C_SOURCES) /dev/null) \
	$(shell grep -liE '^[[:space:]]*include[[:space:]]+[^[:space:];]+/[A-Za-z0-9_]+\.inc' $(filter %.asm,$(SOURCES)) /dev/null)
GEN_MARKS := $(GENERATING:%=build/gen/%.ok)
STUB_MARKS := $(GENERATING:%=build/stub/gen/%.ok)
# Each stamp lists the includes written by its generator. Recreate missing files
# before compiling, even when the source and the stamp are both up to date.
missing = $(if $1,$(filter-out $(wildcard $1),$1),empty)
$(foreach m,$(wildcard $(GEN_MARKS) $(STUB_MARKS)),$(if $(call missing,$(file <$m)),$(eval $m: FORCE)))
ifneq ($(and $(filter source,$(GOALS)),$(filter $(GENERATING),$(SOURCE))),)
ifeq ($(wildcard orig/default.xbe),)
$(error $(SOURCE) needs game data. Run make setup XBE=path/to/default.xbe or make check without a disc)
endif
endif
PROBES := $(C_SOURCES:%=build/probe/%.obj)
objects = $(patsubst %,$1/%.obj,$(filter-out %.def,$2)) $(patsubst %,$1/%.lib,$(filter %.def,$2))
OBJECTS := $(call objects,build/obj,$(SOURCES))
STUBBED := $(call objects,build/check/obj,$(SOURCES))
LISTED := $(call objects,build/exact/obj,$(SOURCES))
# The default build assembles its import table from the .def file.
DIRECT := $(patsubst %,build/direct/obj/%.obj,$(filter-out %.def,$(SOURCES)))
# Each C or C++ object has a .d file listing its header dependencies.
COMPILED := $(patsubst %,build/obj/%.obj,$(C_SOURCES)) $(patsubst %,build/check/obj/%.obj,$(C_SOURCES)) $(PROBES) \
	$(if $(filter exact placements,$(GOALS)),$(patsubst %,build/exact/obj/%.obj,$(C_SOURCES))) \
	$(if $(DEFAULT),$(C_SOURCES:%=build/direct/obj/%.obj))
endif

# Search the project and generated headers before the compiler headers.
includes = /I src /I sdk/include /I sdk /I $1/src /I $1/sdk /I $(MSVC)/Include
# $1 selects the generated headers and $2 supplies the compiler options.
compile = $(PYTHON) tools/compile.py $@ $< $2 $(if $(filter %.c %.cpp,$<),$(call includes,$1),$(if $(and $1,$(filter \
	%.asm,$<)),/I $1/src /I $1/sdk))
status = printf '  %-6s %s\n' '$1' '$2'

## build the unsigned Xbox executable and compare the whole file with the disc
all: build/verify.ok

## build without the game and compare against config/stub.txt
check: build/check.ok

## link with free addresses and compare function by function
compare: build/compare/verify.ok

## update config/stub.txt after make compare passes
record: build/compare/verify.ok build/check/default.xbe build/check/default.map
	$(Q)$(PYTHON) tools/record.py --write build/check/default.exe build/check/default.map build/compare/verify.txt

## link with free addresses and check references against the compiler listings
exact: build/exact/verify.ok

## update config/layout.txt after moving code or data
placements: build/exact/verify.ok
	$(Q)$(PYTHON) tools/placements.py build/exact orig/default.xbe

## compile one file with the usual build options
source: $(if $(SOURCE),build/obj/$(SOURCE).$(if $(filter %.def,$(SOURCE)),lib,obj))
ifneq ($(filter source,$(GOALS)),)
ifneq ($(words $(SOURCE)) $(filter $(SOURCE),$(SOURCES)),1 $(SOURCE))
$(error SOURCE=$(SOURCE): make source takes one source that config/splits.txt lists)
endif
endif

## print verified function and data counts by library
progress: build/compare/verify.ok build/compare/default.map
	$(Q)$(PYTHON) tools/progress.py build/compare/default.exe build/compare/default.map build/compare/verify.txt

## check source style, formatting and build manifests
lint: | $(CLANG_FORMAT)
	$(Q)$(PYTHON) tools/lint.py --format $(CLANG_FORMAT) $(FORMATTED) $(filter %.asm,$(SOURCES))

## format every source and header in place
format: | $(CLANG_FORMAT)
	$(Q)$(CLANG_FORMAT) -i $(FORMATTED)

## run the tests without a disc
test:
	$(Q)PYTHONPATH=tools $(PYTHON) -m unittest discover -s tests $(if $(filter-out 0,$(V)),-v,-q)

## verify XBE and install it as orig/default.xbe
setup: override export XBE := $(value XBE)
setup:
	$(if $(value XBE),,$(error Usage: make setup XBE=path/to/default.xbe))
	$(Q)$(PYTHON) tools/setup.py

## remove build/
clean:
	$(Q)rm -rf build

## list these goals and settings
help:
	$(Q)awk '/^## [A-Z_]+=/ { settings = settings sprintf("%-20s%s\n", substr($$2, 1, length($$2) - 1), substr($$0, length($$2) + 5)); next } \
		/^## / { does = substr($$0, 4); getline; printf "%-20s%s\n", substr($$1, 1, length($$1) - 1), does } \
		END { printf "\n%s", settings }' $(MAKEFILE_LIST)

# The game, checked against SHA256SUMS before anything reads it
build/orig.ok: orig/default.xbe SHA256SUMS
	$(Q)awk '$$2 == "orig/default.xbe" { n++; line = $$0 } END { if (n != 1) exit 1; print line }' SHA256SUMS | \
		sha256sum --quiet -c - || { echo 'orig/default.xbe failed verification. Run make setup XBE=path/to/default.xbe'; false; }
	$(Q)mkdir -p $(@D) && touch $@

# Generate placeholders first. Disc data depends on the types in the probe.
build/stub/gen/%.ok: % config/data.txt tools/data.py tools/config.py
	$(Q)$(PYTHON) tools/data.py --stub $< build/stub/gen
build/gen/%.ok: % build/probe/%.obj build/orig.ok config/layout.txt config/data.txt config/symbols.txt tools/data.py tools/codeview.py \
		tools/config.py tools/xbe.py
	@$(call status,data,$<)
	$(Q)$(PYTHON) tools/data.py $< build/gen build/probe/$<.obj orig/default.xbe
build/gen/%.asm.ok: %.asm build/orig.ok config/layout.txt config/data.txt config/symbols.txt tools/data.py tools/config.py tools/xbe.py
	@$(call status,data,$<)
	$(Q)$(PYTHON) tools/data.py $< build/gen orig/default.xbe
$(PROBES): build/probe/%.obj: % build/obj/%.cmd build/tools.id | $$(filter build/stub/gen/$$*.ok,$$(STUB_MARKS))
	@$(call status,probe,$<)
	$(Q)$(call compile,build/stub/gen,$(filter-out /GL /Z7,$(call options,$<)) /GL- /Z7)

# Compile separate objects for disc data and placeholders.
$(filter %.obj,$(OBJECTS)): build/obj/%.obj: % build/obj/%.cmd build/tools.id | $$(filter build/gen/$$*.ok,$$(GEN_MARKS))
	@$(call status,cc,$<)
	$(Q)$(call compile,build/gen,$(call options,$<))
$(filter %.obj,$(STUBBED)): build/check/obj/%.obj: % build/obj/%.cmd build/tools.id | $$(filter build/stub/gen/$$*.ok,$$(STUB_MARKS))
	@$(call status,cc,$<)
	$(Q)$(call compile,build/stub/gen,$(call options,$<))
$(patsubst %,build/obj/%.obj,$(filter %.asm,$(GENERATING))): build/obj/%.obj: build/gen/%.ok
$(patsubst %,build/check/obj/%.obj,$(filter %.asm,$(GENERATING))): build/check/obj/%.obj: build/stub/gen/%.ok
build/obj/%.lib: % build/tools.id
	@$(call status,lib,$<)
	$(Q)$(call compile)
build/check/obj/%.lib: % build/tools.id
	@$(call status,lib,$<)
	$(Q)$(call compile)

# make and make exact request a listing beside each C or C++ object. With /GL
# the linker writes it. Otherwise the compiler does. Recompile and link again
# to restore a missing listing in either case.
ifneq ($(filter exact placements,$(GOALS)),)
LISTINGS := $(C_SOURCES:%=build/exact/obj/%.obj.cod)
FOUND_LISTINGS := $(wildcard $(LISTINGS))
$(patsubst %.cod,%,$(filter-out $(FOUND_LISTINGS),$(LISTINGS))): FORCE
endif
$(filter %.obj,$(LISTED)): build/exact/obj/%.obj: % build/obj/%.cmd build/tools.id | $$(filter build/gen/$$*.ok,$$(GEN_MARKS))
	@$(call status,cc,$<)
	$(Q)$(call compile,build/gen,$(call options,$<) $(if $(filter %.c %.cpp,$<),/FAc /Fa$@.cod))
$(patsubst %,build/exact/obj/%.obj,$(filter %.asm,$(GENERATING))): build/exact/obj/%.obj: build/gen/%.ok
build/exact/obj/%.lib: % build/tools.id
	@$(call status,lib,$<)
	$(Q)$(call compile)

# Keep a separate set of objects. The code generator writes listings into
# the directories recorded in /GL objects as it links them.
ifneq ($(DEFAULT),)
DIRECT_LISTINGS := $(C_SOURCES:%=build/direct/obj/%.obj.cod)
DIRECT_FOUND := $(wildcard $(DIRECT_LISTINGS))
$(patsubst %.cod,%,$(filter-out $(DIRECT_FOUND),$(DIRECT_LISTINGS))): FORCE
endif
DIRECT_STRINGS := src/ui/draw_list.cpp src/render/vertex_buffer_pool.cpp src/file/root_path.cpp
direct_options = $(if $(filter $(DIRECT_STRINGS),$1),/I build/direct) $(call options,$1)
# Probe the unmodified definitions for linkage and size. The generator
# writes only changed files, so a local edit need not recompile the game.
SEGMENT_INPUTS := $(filter src/%.c src/%.cpp sdk/d3d8/%.cpp sdk/libcmt/cxx/vector_constructor_iterator.cpp src/unit/units.asm,$(SOURCES))
ONLINE_DATA := src/online/live.data.cpp src/online/logon_screen.data.cpp
COMPILED += $(if $(DEFAULT),$(ONLINE_DATA:%=build/direct/obj/%.obj))
SEGMENT_FILES := $(addprefix build/direct/source/,$(SEGMENT_INPUTS) $(ONLINE_DATA)) build/direct/storage.inc build/direct/xstring
ifneq ($(DEFAULT),)
ifneq ($(filter-out $(wildcard $(SEGMENT_FILES)),$(SEGMENT_FILES)),)
build/direct/storage.ok: FORCE
endif
endif
build/direct/storage.ok: $(wildcard $(MSVC)/Include/xstring) $(SEGMENT_INPUTS) $(PROBES) \
		tools/segments.py tools/readonly.py tools/d3d.py tools/codeview.py tools/config.py tools/image.py tools/coff.py \
		config/symbols.txt config/splits.txt config/layout.txt tools/sdkorder.py tools/linkdata.py tools/xbe.py build/orig.ok
	@$(call status,order,globals)
	$(Q)$(PYTHON) tools/segments.py build/direct orig/default.xbe && touch $@
$(SEGMENT_FILES): build/direct/storage.ok ;
direct_source = $(if $(filter $1,$(SEGMENT_INPUTS)),build/direct/source/)$1
$(DIRECT): build/direct/obj/%.obj: $$(call direct_source,$$*) build/obj/%.cmd build/tools.id | $$(filter build/gen/$$*.ok,$$(GEN_MARKS))
	@$(call status,cc,$@)
	$(Q)$(call compile,build/gen,$(call direct_options,$(patsubst build/direct/source/%,%,$<)) $(if $(filter %.c %.cpp,$<),/FAc /Fa$@.cod))
$(DIRECT_STRINGS:%=build/direct/obj/%.obj): build/direct/xstring
$(ONLINE_DATA:%=build/direct/obj/%.obj): build/direct/obj/%.data.cpp.obj: build/direct/source/%.data.cpp build/direct/obj/%.cpp.obj
	@$(call status,cc,$@)
	$(Q)$(call compile,build/gen,/GL- /O2)
$(patsubst %,build/direct/obj/%.obj,$(filter %.asm,$(GENERATING))): build/direct/obj/%.obj: build/gen/%.ok
build/direct/sections.obj: config/sections.asm build/direct/storage.inc build/tools.id build/driver
	@$(call status,asm,$<)
	$(Q)$(call compile,,/I build/direct)

# All variants share the compiler driver and the per-file warning policy.
$(OBJECTS) $(STUBBED) $(PROBES) $(LISTED) $(DIRECT) $(ONLINE_DATA:%=build/direct/obj/%.obj) build/direct/sections.obj: \
		tools/compile.py tools/wibo.py tools/config.py config/compilers.mk

# MASM searches the source directory for handwritten includes.
ASM_DEPS := $(shell awk 'tolower($$1) == "include" && $$2 !~ /\// { print FILENAME ":" $$2 }' $(filter %.asm,$(SOURCES)) /dev/null)
define asm_dependency
$(addsuffix /$1.obj,build/obj build/check/obj build/exact/obj build/direct/obj): $(dir $1)$2
endef
$(foreach pair,$(ASM_DEPS),$(eval $(call asm_dependency,$(word 1,$(subst :, ,$(pair))),$(word 2,$(subst :, ,$(pair))))))

# Image construction and verification
IMAGEBLD := $(addprefix tools/,imagebld.py executable.py image.py xbe.py config.py)
VERIFIER := $(addprefix tools/,verify.py report.py listing.py compare.py things.py probes.py x86.py layout.py gathered.py inserted.py \
	codeview.py image.py xbe.py config.py setup.py)

# LINK writes the PE and map together. Either may trigger a relink.
build/compare/default.exe build/compare/default.map &: $(OBJECTS) config/splits.txt config/compilers.mk tools/link.py tools/wibo.py build/tools.id
	@$(call status,link,build/compare/default.exe)
	$(Q)$(PYTHON) tools/link.py build/compare/default.exe $(OBJECTS)
build/check/default.exe build/check/default.map &: $(STUBBED) config/splits.txt config/compilers.mk tools/link.py tools/wibo.py build/tools.id
	@$(call status,link,build/check/default.exe)
	$(Q)$(PYTHON) tools/link.py build/check/default.exe $(STUBBED)
build/compare/default.xbe: build/compare/default.exe build/compare/default.map build/orig.ok config/xbe.toml config/symbols.txt $(IMAGEBLD)
	@$(call status,xbe,$@)
	$(Q)$(PYTHON) tools/imagebld.py build/compare/default.exe build/compare/default.map orig/default.xbe $@
build/check/default.xbe: build/check/default.exe build/check/default.map config/xbe.toml config/symbols.txt $(IMAGEBLD)
	@$(call status,xbe,$@)
	$(Q)$(PYTHON) tools/imagebld.py --stub build/check/default.exe build/check/default.map $@
build/compare/verify.ok: build/compare/default.xbe build/compare/default.map $(PROBES) config/symbols.txt config/splits.txt config/data.txt \
		config/layout.txt $(VERIFIER) $(or $(wildcard build/compare/verify.txt),FORCE)
	@$(call status,verify,build/compare/default.xbe)
	$(Q)rm -f $@
	$(Q)$(PYTHON) tools/report.py build/compare/verify.txt build/compare/default.exe build/compare/default.map \
		build/compare/default.xbe orig/default.xbe build/probe
	$(Q)touch $@

# Collect compiler listings for the stricter comparison.
build/exact/default.exe build/exact/default.map &: $(LISTED) config/splits.txt config/compilers.mk tools/link.py tools/wibo.py build/tools.id
	@$(call status,link,build/exact/default.exe)
	$(Q)HUNG=0 $(PYTHON) tools/link.py build/exact/default.exe $(LISTED)
build/exact/default.xbe: build/exact/default.exe build/exact/default.map build/orig.ok config/xbe.toml config/symbols.txt $(IMAGEBLD)
	@$(call status,xbe,$@)
	$(Q)$(PYTHON) tools/imagebld.py build/exact/default.exe build/exact/default.map orig/default.xbe $@
build/exact/verify.ok: build/exact/default.xbe build/exact/default.map $(PROBES) config/symbols.txt config/splits.txt config/data.txt \
		config/layout.txt $(VERIFIER) $(FOUND_LISTINGS) $(or $(wildcard build/exact/verify.txt),FORCE)
	@$(call status,verify,build/exact/default.xbe)
	$(Q)rm -f $@
	$(Q)$(PYTHON) tools/report.py build/exact/verify.txt --listings build/exact/obj build/exact/default.exe build/exact/default.map \
		build/exact/default.xbe orig/default.xbe build/probe
	$(Q)touch $@

# The default build links once, from its own objects and their probes.
# Record the driver so changing WINE forces a fresh link and a fresh check,
# which reads it. A tree without this stamp may hold another link's files
# under the same names, and writing the stamp links again.
build/driver: FORCE
	$(Q)$(call stamp,printf '%s\n' '$(if $(WINE),wine $(WINE),wibo $(WIBO))')
build/default.exe build/default.map &: $(DIRECT) $(PROBES) $(filter %.def,$(SOURCES)) \
		$(ONLINE_DATA:%=build/direct/obj/%.obj) \
		build/driver build/direct/sections.obj build/orig.ok config/layout.txt $(IMAGEBLD) \
		config/splits.txt config/symbols.txt config/data.txt config/compilers.mk config/xbe.toml \
		tools/direct.py tools/linkdata.py tools/coff.py tools/sdkorder.py tools/segments.py \
		tools/data.py tools/codeview.py tools/link.py tools/wibo.py tools/compile.py tools/readonly.py config/reals.txt \
		tools/config.py tools/image.py build/tools.id
	@$(call status,link,build/default.exe)
	$(Q)WINE="$(WINE)" $(PYTHON) tools/direct.py link
build/default.xbe: build/default.exe build/default.map build/orig.ok config/xbe.toml $(IMAGEBLD)
	@$(call status,xbe,$@)
	$(Q)$(PYTHON) tools/imagebld.py build/default.exe build/default.map orig/default.xbe $@
build/verify.ok: build/default.xbe build/default.map $(PROBES) config/symbols.txt config/splits.txt config/data.txt \
		config/layout.txt $(VERIFIER) $(DIRECT_FOUND) tools/sdkorder.py build/driver \
		$(or $(wildcard build/verify.txt),FORCE)
	@$(call status,verify,build/default.xbe)
	$(Q)rm -f $@
	$(Q)$(PYTHON) tools/report.py build/verify.txt --direct --listings build/direct/obj build/default.exe build/default.map \
		build/default.xbe orig/default.xbe build/probe --then tools/direct.py check
	$(Q)touch $@

# A missing baseline must fail even if a previous check passed.
build/check.ok: build/check/default.xbe build/check/default.map $(or $(wildcard config/stub.txt),FORCE) config/symbols.txt config/splits.txt \
		tools/record.py tools/report.py tools/coff.py tools/image.py tools/config.py
	@$(call status,record,build/check/default.xbe)
	$(Q)$(PYTHON) tools/record.py build/check/default.exe build/check/default.map && touch $@

# Preserve timestamps on unchanged compiler options and toolchain hashes.
# Check program hashes after any downloads.
empty :=
space := $(empty) $(empty)
keep = $(if $(and $(wildcard $1),$(filter x$(subst $(space),|,$(strip $2)),x$(subst $(space),|,$(strip $(file <$1))))),,$(file >$1,$(strip $2)))
ifneq ($(and $(COMPILING),$(SOURCES)),)
$(shell mkdir -p $(sort $(dir $(SOURCES:%=build/obj/%))))
$(foreach s,$(SOURCES),$(call keep,build/obj/$s.cmd,$(call options,$s)))
endif
# Run the stamp command in the recipe so a dry run never hashes missing tools.
stamp = set -e; mkdir -p $(@D); tmp=$@.$$$$.part; trap 'rm -f "$$tmp"' EXIT; \
	$1 > "$$tmp"; if ! cmp -s "$$tmp" "$@"; then mv "$$tmp" "$@"; fi
build/tools.id: FORCE | $(WIBO) $(MSVC)/Bin/cl.exe
	$(Q)$(call stamp,sha256sum $(WIBO) $(MSVC)/Bin/*.exe $(MSVC)/Bin/*.dll)

# Missing dependency files trigger recompilation.
ifneq ($(COMPILING),)
$(COMPILED): %: %.d
$(COMPILED:%=%.d): ;
-include $(COMPILED:%=%.d)
endif

# Verify every download against tools/SHA256SUMS. Include the digest
# in the install stamp so a changed pin forces a fresh install.
# Build wibo from a commit with lstrcmpiA, which link.exe imports.
fetch = sum=$$(awk '$$2 == "$2" { n++; sum = $$1 } END { if (n == 1) print sum }' tools/SHA256SUMS) && \
	{ [ -n "$$sum" ] || { echo '$2: not on one line of tools/SHA256SUMS'; false; }; } && \
	(trap 'rm -f $2.part' EXIT; curl -fsSL --connect-timeout 30 --speed-limit 1 --speed-time 120 --max-time 1800 \
		-o $2.part '$1' && echo "$$sum  $2.part" | sha256sum --quiet -c - && mv $2.part $2)
# $(call installed,STAMP,PIN) expands to FORCE unless STAMP contains PIN.
installed = $(if $(filter x$(subst $(space),|,$2),x$(subst $(space),|,$(strip $(file <$1)))),,FORCE)
digest = $(word 1,$(shell awk '$$2 == "tools/$1" { print $$1 }' tools/SHA256SUMS))
PYPI := https://files.pythonhosted.org/packages/py2.py3
# The 7.0 archive contains Visual C++ 7.1 (cl 13.10.3077).
MSVC_ARCHIVE := https://github.com/OmniBlade/decomp.me/releases/download/msvcwin9x/msvc7.0.tar.gz
MSVC_PIN := $(MSVC_ARCHIVE) $(call digest,msvc71.tar.gz)
tools/msvc71/Bin/cl.exe: $(call installed,tools/msvc71/installed.txt,$(MSVC_PIN))
	@$(call status,fetch,tools/msvc71)
	$(Q)$(call fetch,$(MSVC_ARCHIVE),tools/msvc71.tar.gz)
	$(Q)rm -rf tools/msvc71 && mkdir -p tools/msvc71 && tar -xzf tools/msvc71.tar.gz -C tools/msvc71 && rm tools/msvc71.tar.gz
	$(Q)echo '$(MSVC_PIN)' > tools/msvc71/installed.txt
WIBO_COMMIT := 9f6f2cf13d826d49ce0f8dc068895c3f38a98ae4
LIBCLANG := libclang-18.1.1-py2.py3-none-manylinux2010_x86_64.whl
WIBO_PIN := $(WIBO_COMMIT) $(LIBCLANG) $(call digest,wibo.tar.gz) $(call digest,$(LIBCLANG))
tools/wibo: $(call installed,tools/wibo.txt,$(WIBO_PIN))
	@$(call status,fetch,tools/wibo)
	$(Q)$(call fetch,https://github.com/decompals/wibo/archive/$(WIBO_COMMIT).tar.gz,tools/wibo.tar.gz)
	$(Q)$(call fetch,$(PYPI)/l/libclang/$(LIBCLANG),tools/$(LIBCLANG))
	$(Q)rm -rf build/wibo && mkdir -p build/wibo && tar -xzf tools/wibo.tar.gz -C build/wibo --strip-components=1
	$(Q)$(PYTHON) -m venv build/wibo/venv && build/wibo/venv/bin/pip install -q --no-index tools/$(LIBCLANG)
	@$(call status,cmake,build/wibo)
	$(Q)cd build/wibo && { cmake --preset release64 -DPython3_EXECUTABLE="$$PWD/venv/bin/python3" \
		-DLIBCLANG_LIBRARY=$$(venv/bin/python3 -c 'import clang, os; print(os.path.dirname(clang.__file__))')/native/libclang.so \
		&& cmake --build build/release64 --parallel 2; } > cmake.log 2>&1 || \
		{ result=$$?; tail -n 180 cmake.log; exit $$result; }
	$(Q)cp build/wibo/build/release64/wibo $@ && rm tools/wibo.tar.gz tools/$(LIBCLANG)
	$(Q)echo '$(WIBO_PIN)' > tools/wibo.txt
# When building wibo, liburing's configure splits the installation prefix
# under build/wibo at spaces.
ifneq ($(and $(COMPILING),$(word 2,$(CURDIR)),$(filter tools/wibo,$(WIBO)),$(call \
	installed,tools/wibo.txt,$(WIBO_PIN))),)
$(error $(CURDIR): building wibo needs a path without spaces. Set WIBO=path to use an existing build)
endif
CLANG_FORMAT_WHEEL := clang_format-22.1.8-py2.py3-none-manylinux_2_27_x86_64.manylinux_2_28_x86_64.whl
FORMAT_PIN := $(CLANG_FORMAT_WHEEL) $(call digest,$(CLANG_FORMAT_WHEEL))
tools/llvm/bin/clang-format: $(call installed,tools/llvm/installed.txt,$(FORMAT_PIN))
	@$(call status,fetch,tools/llvm)
	$(Q)$(call fetch,$(PYPI)/c/clang-format/$(CLANG_FORMAT_WHEEL),tools/$(CLANG_FORMAT_WHEEL))
	$(Q)rm -rf tools/llvm && $(PYTHON) -m venv tools/llvm && tools/llvm/bin/pip install -q --no-index tools/$(CLANG_FORMAT_WHEEL)
	$(Q)rm tools/$(CLANG_FORMAT_WHEEL) && echo '$(FORMAT_PIN)' > tools/llvm/installed.txt

FORCE:
.PHONY: all check compare record exact placements source progress lint format test setup clean help FORCE
.DELETE_ON_ERROR:
