#!/bin/sh
# Cross-compiles Braille Calendar against the Bread SDK, the way openbread
# builds Package Manager.
#
#   sh build.sh SDK_DIR OUT_DIR
#
# SDK_DIR  a checkout of https://github.com/LibreBraille/bread-sdk
# OUT_DIR  receives the braille-calendar binary
#
# Needs arm-linux-gnueabihf-gcc (Debian: crossbuild-essential-armhf), make and python3.
set -eu
sdk=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
here=$(cd "$(dirname "$0")" && pwd)

# The SDK builds libbread-app.so to link against, and import stubs that pin
# glibc symbols to the versions on the reader (glibc 2.26).
make -C "$sdk" dist/libbread-app.so

cflags='-std=gnu11 -O2 -Wall -Wextra -Werror'
# The reader's glibc predates 64-bit time_t on 32-bit ARM, so time(), localtime_r()
# and stat() must bind to the 32-bit symbols it has.
armflags='-mcpu=cortex-a5 -mfpu=vfpv3-d16 -mfloat-abi=hard -fno-tree-vectorize -D_TIME_BITS=32 -D_FILE_OFFSET_BITS=32'
wrap='-Wl,--wrap=dlopen,--wrap=dlsym,--wrap=dlclose,--wrap=dlerror,--wrap=dladdr,--wrap=dladdr1'
arm-linux-gnueabihf-gcc $cflags $armflags \
    -I"$here/source" -I"$sdk/runtime/source" -no-pie \
    "$here/source/main.c" "$here/source/calendar.c" "$here/source/ics.c" "$sdk/build/glibc-compat.c" \
    -Wl,--wrap=__libc_start_main $wrap -L"$sdk/dist" -lbread-app \
    -Wl,--enable-new-dtags,-rpath,/opt/lib/bread-app-runtime \
    -L"$sdk/dist/obj/imports" -Wl,--no-as-needed -l:libdl.so.2 -Wl,--as-needed \
    -o "$out/braille-calendar"
# Refuse a binary that would not load on the reader.
python3 -I "$sdk/build/check-target-abi.py" --policy consumer "$out/braille-calendar"
