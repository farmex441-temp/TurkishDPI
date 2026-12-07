# TurkishDPI build (MinGW-w64 GCC or llvm-mingw).
#   make ARCH=x86_64
#   make ARCH=i686
# The exe never contains WinDivert: its signed DLL and driver ship next to
# it in the release zip (see .github/workflows/build.yml).
ARCH      ?= x86_64
CPREFIX   ?= $(ARCH)-w64-mingw32-
CC        := $(CPREFIX)gcc
WINDRES   := $(CPREFIX)windres
WINDIVERT ?= third_party/WinDivert
OUT       ?= build/$(ARCH)

# make VERSION=X.Y.Z relabels the build (all five version macros of
# src/app/version.h, so the exe's file version follows): for the update test
# (tools/e2e_update.ps1). Without VERSION nothing changes. Releases never use it.
# Only a command-line VERSION counts (an environment variable of that generic name
# is ignored) and it must be three numbers, each 0 or without leading zeros
# (2.010.0 would be octal in C) and at most 65535 (a PE version field).
ifeq ($(origin VERSION),command line)
ifneq ($(VERSION),)
VER_PARTS  := $(subst ., ,$(VERSION))
VER_NONNUM := $(subst 0,,$(subst 1,,$(subst 2,,$(subst 3,,$(subst 4,,$(subst 5,,$(subst 6,,$(subst 7,,$(subst 8,,$(subst 9,,$(subst .,,$(VERSION))))))))))))
VER_BAD    := $(strip $(VER_NONNUM) $(filter-out 3,$(words $(VER_PARTS))) $(filter .%,$(VERSION)) $(filter %.,$(VERSION)) $(findstring ..,$(VERSION)) \
              $(foreach p,$(VER_PARTS),$(if $(filter-out 0,$(p)),$(filter 0%,$(p)))))
# digits only from here on, so the shell test below cannot be fed anything else
VER_BIG    := $(if $(VER_BAD),,$(foreach p,$(VER_PARTS),$(if $(filter ok,$(shell test $(p) -le 65535 2>/dev/null && echo ok)),,big)))
ifneq ($(strip $(VER_BAD) $(VER_BIG)),)
$(error VERSION must be X.Y.Z: three numbers 0..65535 without leading zeros (got '$(VERSION)'))
endif
VER_DEFS := -DTURKISHDPI_VER_MAJOR=$(word 1,$(VER_PARTS)) \
            -DTURKISHDPI_VER_MINOR=$(word 2,$(VER_PARTS)) \
            -DTURKISHDPI_VER_PATCH=$(word 3,$(VER_PARTS)) \
            -DTURKISHDPI_VERSION_TOKEN=$(VERSION)
endif
else
VERSION :=
endif
VER_STAMP := $(OUT)/obj/version.stamp

CFLAGS  := -std=gnu11 -O2 -pipe -Wall -Wextra -Wno-unused-parameter \
           -Wno-sign-compare -Wno-missing-field-initializers \
           -DWINDIVERTEXPORT=extern \
           -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 \
           -I$(WINDIVERT)/include -Isrc/engine -Isrc/app \
           -ffunction-sections \
           $(VER_DEFS)
# No -fdata-sections: with GCC/GNU ld on MinGW it puts every large zero-initialised
# static (the .bss arrays of dns.c, tcpdpi.c, engine.c, system.c ...) into its
# own ".data$name" input section, so ~0.9 MB of zeros lands in the file's .data
# section instead of .bss (the CI step "Check that zero-initialised data ..." shows .data).
# Reproducible exes: the only thing in the exe that depends on when it was
# built is the PE TimeDateStamp. The linker takes it from SOURCE_DATE_EPOCH
# when that is set (CI exports the commit time); without the variable a local
# build keeps the real build time. Deliberately NOT zero (--no-insert-timestamp):
# a 1970 timestamp is an unusual header value on a binary that malware
# classifiers look at closely, the commit time is an ordinary one. No part of
# the build folder is in the exe (sources are compiled by relative path).
# -S drops only the DWARF debug info that the static MinGW libraries bring
# in; the symbol table stays on purpose (never -s: see CLAUDE.md, VirusTotal).
LDFLAGS := -mwindows -static -Wl,--gc-sections -Wl,-S \
           -Wl,--dynamicbase,--nxcompat,--tsaware
# MAP=<file> writes a linker map (CI uploads it to inspect section sizes)
ifneq ($(MAP),)
LDFLAGS += -Wl,-Map=$(MAP)
endif
ifeq ($(ARCH),x86_64)
LDFLAGS += -Wl,--high-entropy-va
endif
# winhttp, iphlpapi (and gdiplus, dnsapi, bcrypt) are deliberately NOT linked: they are not
# KnownDLLs (gdiplus on Windows 7/8), so as static imports of this elevated exe they would be looked up
# in its (possibly user-writable) folder first. src/app/sysdll.c loads them
# from System32 at run time.
LIBS    := -lws2_32 -lshell32 -lole32 -luser32 -ladvapi32 -luuid -lcomctl32 -lgdi32

# SHA-256 of the WinDivert.dll that ships next to the exe; the engine refuses
# any other DLL (src/engine/windivert_dyn.c). Taken from the WinDivert folder
# used for the build (CI: the checksum-pinned official archive).
# REQUIRE_WINDIVERT_HASH=1 (CI) turns a missing DLL into a build error.
WDARCH := $(if $(filter x86_64,$(ARCH)),x64,x86)
WINDIVERT_DLL := $(WINDIVERT)/$(WDARCH)/WinDivert.dll
# read from stdin: sha256sum escapes its output line when the path holds a backslash
WINDIVERT_DLL_SHA256 ?= $(shell [ -f "$(WINDIVERT_DLL)" ] && sha256sum < "$(WINDIVERT_DLL)" | cut -c1-64)
ifneq ($(WINDIVERT_DLL_SHA256),)
CFLAGS += -DWINDIVERT_DLL_SHA256=\"$(WINDIVERT_DLL_SHA256)\"
else ifeq ($(REQUIRE_WINDIVERT_HASH),1)
$(error $(WINDIVERT_DLL) not found: cannot pin its SHA-256)
else
$(warning $(WINDIVERT_DLL) not found: this exe pins no WinDivert.dll hash (local build only, never release it))
endif
# The drivers are pinned too: WinDivert.dll installs whichever .sys sits next
# to it as a kernel driver. x64 packages ship WinDivert64.sys; x86 packages
# ship both (WinDivert64.sys is used on 64-bit Windows).
WINDIVERT_SYS64 := $(WINDIVERT)/$(WDARCH)/WinDivert64.sys
WINDIVERT_SYS32 := $(WINDIVERT)/$(WDARCH)/WinDivert32.sys
WINDIVERT_SYS64_SHA256 ?= $(shell [ -f "$(WINDIVERT_SYS64)" ] && sha256sum < "$(WINDIVERT_SYS64)" | cut -c1-64)
WINDIVERT_SYS32_SHA256 ?= $(shell [ -f "$(WINDIVERT_SYS32)" ] && sha256sum < "$(WINDIVERT_SYS32)" | cut -c1-64)
ifneq ($(WINDIVERT_SYS64_SHA256),)
CFLAGS += -DWINDIVERT_SYS64_SHA256=\"$(WINDIVERT_SYS64_SHA256)\"
else ifeq ($(REQUIRE_WINDIVERT_HASH),1)
$(error $(WINDIVERT_SYS64) not found: cannot pin its SHA-256)
else
$(warning $(WINDIVERT_SYS64) not found: this exe pins no WinDivert64.sys hash (local build only, never release it))
endif
ifneq ($(WINDIVERT_SYS32_SHA256),)
CFLAGS += -DWINDIVERT_SYS32_SHA256=\"$(WINDIVERT_SYS32_SHA256)\"
else ifeq ($(REQUIRE_WINDIVERT_HASH)$(WDARCH),1x86)
$(error $(WINDIVERT_SYS32) not found: cannot pin its SHA-256)
else ifeq ($(WDARCH),x86)
$(warning $(WINDIVERT_SYS32) not found: this exe pins no WinDivert32.sys hash (local build only, never release it))
endif

ENGINE_SRC := $(wildcard src/engine/*.c src/engine/core/*.c)
APP_SRC    := $(wildcard src/app/*.c)
OBJS := $(patsubst src/%.c,$(OUT)/obj/%.o,$(ENGINE_SRC) $(APP_SRC)) $(OUT)/obj/res.o
# The window code (painting, layout, page views, motion) is not a hot path:
# optimised for size. Engine, controller, probes and updater stay at -O2.
UI_SRC  := ui uihome uisite uisettings uidetails motion
UI_OBJS := $(patsubst %,$(OUT)/obj/app/%.o,$(UI_SRC))
$(UI_OBJS): CFLAGS += -Os

.PHONY: all clean
all: $(OUT)/TurkishDPI.exe

$(OUT)/obj/%.o: src/%.c $(wildcard src/*/*.h src/*/*/*.h) $(VER_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# the pinned hash is compiled in: rebuild when the DLL changes
# A stamp holding the pins, rewritten only when they change: the object is
# rebuilt when a pin appears, disappears or changes - file dates alone miss
# that (a zip keeps old dates).
WDPIN_STAMP := $(OUT)/obj/wdpin.stamp
$(WDPIN_STAMP): FORCE
	@mkdir -p $(dir $@)
	@echo "$(WINDIVERT_DLL_SHA256) $(WINDIVERT_SYS64_SHA256) $(WINDIVERT_SYS32_SHA256)" > $@.tmp
	@cmp -s $@.tmp $@ || cp -f $@.tmp $@
	@rm -f $@.tmp
$(OUT)/obj/engine/windivert_dyn.o: $(WDPIN_STAMP)
.PHONY: FORCE
FORCE:
# rewritten only when VERSION changes, so the objects are rebuilt exactly then
$(VER_STAMP): FORCE
	@mkdir -p $(dir $@)
	@echo "$(VERSION)" > $@.tmp
	@cmp -s $@.tmp $@ || cp -f $@.tmp $@
	@rm -f $@.tmp

$(OUT)/obj/res.o: src/app/TurkishDPI.rc src/app/TurkishDPI.exe.manifest $(wildcard src/app/res/*.ico) src/app/version.h $(VER_STAMP)
	@mkdir -p $(dir $@)
	$(WINDRES) $(VER_DEFS) -Isrc/app src/app/TurkishDPI.rc -O coff -o $@

# Symbol table trim: -ffunction-sections gives every function its own input
# sections (.text$f, .xdata$f, .pdata$f) and GNU ld keeps one COFF section
# symbol per input section in the exe - three records per function that say
# nothing (about 180 KB on x64). objcopy removes exactly those after the link;
# every function and variable name stays (never -s: see CLAUDE.md). lld writes
# no such symbols, so with llvm-mingw this changes nothing.
# tools/symtrim_check.py fails the build unless the result differs from the
# linked exe only in those symbols (all headers but NumberOfSymbols/CheckSum
# and every section byte identical, every other symbol and function name kept).
OBJCOPY := $(CPREFIX)objcopy
PYTHON  ?= $(shell python3 -c "" >/dev/null 2>&1 && echo python3 || echo python)
LINKED  := $(OUT)/obj/TurkishDPI-linked.exe

$(OUT)/TurkishDPI.exe: $(OBJS)
	$(CC) $(OBJS) $(LDFLAGS) $(LIBS) -o $(LINKED)
	rm -f $@ $@.tmp
	$(OBJCOPY) --wildcard --strip-symbol='.text$$*' --strip-symbol='.xdata$$*' \
	  --strip-symbol='.pdata$$*' $(LINKED) $@.tmp
	$(PYTHON) -I tools/symtrim_check.py $(LINKED) $@.tmp
	mv -f $@.tmp $@

clean:
	rm -rf build
