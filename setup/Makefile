# Makes the setup files, in build. Both programs must be built first.
#
#   mingw32-make           both
#   mingw32-make lite      only the one of Subdio Lite
#
# NSIS must be on PATH, or give NSIS=... APP is the folder that holds subdio.exe.

SHELL := cmd.exe
CC := gcc
NSIS := makensis
APP := ..\src-tauri\target\release
LISTS := kernel32 user32 gdi32 msvcrt
FLAGS := -m32 -march=i586 -mtune=generic -Os -std=gnu17 -fno-math-errno -fno-builtin-sin -fno-builtin-cos -fno-asynchronous-unwind-tables -fno-ident -ffunction-sections -fdata-sections
WARN := -Wall -Wextra -Wno-missing-field-initializers -Wno-cast-function-type -Wno-unused-function -Wframe-larger-than=3800

.PHONY: all full lite clean
all: full lite

full: build/window.dll
	"$(NSIS)" /V2 "/DFILES=$(APP)" setup.nsi

lite: build/window.dll
	"$(NSIS)" /V2 /DLITE setup.nsi

build:
	mkdir build

build/window.dll: window.c ../lite/paint.c $(LISTS:%=build/lib%.a)
	$(CC) $(FLAGS) $(WARN) -shared -nostdlib -nostartfiles -s -Wl,-e,_DllMain@12,--subsystem,windows:5.0,--gc-sections,--no-insert-timestamp -o $@ window.c -Lbuild $(LISTS:%=-l%)

# The functions of Windows it needs. The lists are shared with Subdio Lite.
build/lib%.a: ../lite/win/%.def | build
	dlltool -k -m i386 --as-flags=--32 --temp-prefix build/$* -d $< -l $@

clean:
	if exist build rmdir /s /q build
