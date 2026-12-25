# Builds Subdio Lite with any MinGW GCC for Windows, 64-bit ones included: the
# program itself is always 32-bit, so that one file runs everywhere.
#
#   mingw32-make -j        build/subdio-lite.exe
#   mingw32-make test      the checks, which run on this PC's own processor
#   mingw32-make setup     the setup file (NSIS must be on PATH, or give NSIS=...)

SHELL := cmd.exe
CC := gcc
NSIS := makensis
VERSION := 0.3.0

# A Pentium is enough. Nothing newer is used, not even where it would be there.
TARGET := -m32 -march=i586 -mtune=generic -Os
PLAIN := -std=gnu17 -fno-math-errno -fno-builtin-sin -fno-builtin-cos -fno-asynchronous-unwind-tables -fno-ident -ffunction-sections -fdata-sections
WARN := -Wall -Wextra -Wno-builtin-declaration-mismatch -Wno-missing-field-initializers -Wno-cast-function-type -Wframe-larger-than=3800
# Makes the compiler refuse whatever Windows 2000 doesn't have.
OLD := -D_WIN32_WINNT=0x0500
# BearSSL must not reach for the random numbers and the clock by itself; net.c hands it both.
BARE := -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_URANDOM=0 -DBR_USE_GETENTROPY=0 -DBR_USE_UNIX_TIME=0

TLS := $(patsubst bearssl/src/%.c,build/%.o,$(wildcard bearssl/src/*.c))
LISTS := kernel32 user32 gdi32 msvcrt
SOURCES := $(filter-out test.c,$(wildcard *.c)) $(wildcard *.h) ../src/stations.txt

.PHONY: all test setup clean

all: build/subdio-lite.exe

build:
	mkdir build

# No C runtime: the program starts at its own first function.
build/subdio-lite.exe: build/app.o build/app.res $(TLS) $(LISTS:%=build/lib%.a)
	$(CC) -m32 -nostdlib -nostartfiles -s -Wl,-e,_start@0,--subsystem,windows:5.0,--gc-sections,--no-insert-timestamp -o $@ build/app.o build/app.res $(TLS) -Lbuild $(LISTS:%=-l%)

build/app.o: $(SOURCES) | build
	$(CC) $(TARGET) $(PLAIN) $(WARN) $(OLD) -Ibearssl/inc -c app.c -o $@

build/%.o: bearssl/src/%.c | build
	$(CC) $(TARGET) $(PLAIN) $(BARE) -Ibearssl/inc -Ibearssl/src -c $< -o $@

build/app.res: app.rc app.manifest app.ico | build
	windres -F pe-i386 -O coff -i app.rc -o $@

# These lists hold every Windows function the program needs to start.
build/lib%.a: win/%.def | build
	dlltool -k -m i386 --as-flags=--32 --temp-prefix build/$* -d $< -l $@

test: | build
	$(CC) $(PLAIN) $(WARN) -O1 -g -fsanitize=undefined -fsanitize-trap=undefined test.c -o build/test.exe
	build\test.exe

setup: build/subdio-lite.exe
	"$(NSIS)" /V2 /DVERSION=$(VERSION) setup.nsi

clean:
	if exist build rmdir /s /q build
