#!/bin/bash
# Builds and runs the native test of probe_core.h and solo_core.h, then cross-builds build/RouteArrows.asi with clang-cl
# and lld-link.
#
# It needs LLVM (clang++, clang-cl, lld-link, llvm-lib), the ViceHook SDK (the folder holding inc/ and ViceHook.def: the
# copy in a checkout of Kerosene, https://github.com/ACDevkit/Kerosene, under sdk/vicehook), and an MSVC sysroot in the
# layout clang-cl's -winsysroot takes (a folder holding "VC" and "Windows Kits"). Say where they are in the
# environment, or in a file build.local.sh next to this one (not kept in git), which is read before they are used:
#     VICEHOOK_SDK=/path/to/Kerosene/sdk/vicehook
#     MSVC_SYSROOT=/path/to/msvc
#     LLVM_BIN=/path/to/llvm/bin        (only if the LLVM tools are not on the PATH)
#
# Refuses to run while a wineserver is up: the game may be running, and a build must not compete with it.
# BUILD_WHILE_GAME_RUNS=1 in the environment skips that (build.local.sh is read after this check, so it cannot set
# it), for when you choose to build anyway (run it under nice then).
if [ -z "$BUILD_WHILE_GAME_RUNS" ] && [ "$(pgrep -x wineserver | wc -l)" != "0" ]; then
    echo "wineserver is running (the game may be up): not building." >&2
    exit 1
fi

P="$(cd "$(dirname "$0")" && pwd)" || exit 1
[ -f "$P/build.local.sh" ] && . "$P/build.local.sh"
V="${VICEHOOK_SDK:?set VICEHOOK_SDK to the ViceHook SDK folder, the one holding inc/ and ViceHook.def (see the top of build.sh)}"
sdk="${MSVC_SYSROOT:?set MSVC_SYSROOT to an MSVC sysroot for clang-cl (see the top of build.sh)}"
T="${LLVM_BIN:+$LLVM_BIN/}"
B="$P/build"
mkdir -p "$B" || exit 1

echo "== native test"
"${T}clang++" -std=c++17 -O1 -Wall -Wextra -o "$B/test_core" "$P/test_core.cpp" || exit 1
"$B/test_core" || exit 1

echo "== RouteArrows.asi"
"${T}llvm-lib" /nologo /machine:x64 "/def:$V/ViceHook.def" "/out:$B/ViceHook.lib" || exit 1
"${T}clang-cl" --target=x86_64-pc-windows-msvc -winsysroot "$sdk" -Wno-unused-command-line-argument /nologo /std:c++17 \
    /O2 /EHsc /MT /LD /utf-8 /W3 /Brepro /D_CRT_SECURE_NO_WARNINGS "/I$V/inc" \
    /c "$P/route_probe.cpp" "/Fo$B/route_probe.obj" || exit 1
"${T}lld-link" /nologo /DLL /MACHINE:X64 /Brepro "/winsysroot:$sdk" "/LIBPATH:$B" "$B/route_probe.obj" ViceHook.lib \
    "/OUT:$B/RouteArrows.asi" || exit 1
echo "built $B/RouteArrows.asi"
