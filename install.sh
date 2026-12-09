#!/usr/bin/env bash
set -euo pipefail

if [ "$EUID" -ne 0 ]; then
    echo "error: install.sh must be run with sudo." >&2
    exit 1
fi

PREFIX="${PREFIX:-/usr/local}"
BINDIR="$PREFIX/bin"
LIBDIR="$PREFIX/lib/spp/lib"

echo "Building S++ toolchain..."
if ! command -v gcc >/dev/null 2>&1; then echo "error: gcc not found"; exit 1; fi

ASM_OBJ=""
if command -v nasm >/dev/null 2>&1; then
    echo "Assembling runtime utilities with NASM..."
    if [[ "$(uname -s)" == "Darwin" ]]; then
        nasm -f macho64 src/modules/asm/sppRuntimeUtil.asm -o sppRuntimeUtil.o
    else
        nasm -f elf64 src/modules/asm/sppRuntimeUtil.asm -o sppRuntimeUtil.o
    fi
    ASM_OBJ="sppRuntimeUtil.o"
else
    echo "warning: nasm not found; building without assembly acceleration."
fi

echo "Compiling sppc..."
gcc -std=c99 -O2 -Wall -Wextra -Werror -Isrc/modules src/main.c src/modules/*.c $ASM_OBJ -o sppc -lm

echo "Compiling spm..."
if [ -f "src/spm/main.c" ]; then
    gcc -std=c99 -O2 -Wall -Wextra -Werror src/spm/main.c src/spm/util.c src/spm/config.c src/spm/registry.c src/spm/build.c -o spm -lm
else
    echo "error: spm source not found"
    exit 1
fi

echo "Installing binaries to $BINDIR..."
install -d "$BINDIR"
install -m 755 sppc "$BINDIR/sppc"
install -m 755 spm "$BINDIR/spm"

echo "Installing standard library to $LIBDIR..."
install -d "$LIBDIR"
if [ -d "lib" ]; then
    cp -r lib/* "$LIBDIR/"
elif [ -d "src/lib" ]; then
    cp -r src/lib/* "$LIBDIR/"
fi

rm -f sppc spm sppRuntimeUtil.o

echo "Installation summary:"
"$BINDIR/sppc" --version
"$BINDIR/spm" --version

echo "Success."
echo "note: ensure SPP_HOME is set if libraries are moved:"
echo "      export SPP_HOME=/usr/local/lib/spp"