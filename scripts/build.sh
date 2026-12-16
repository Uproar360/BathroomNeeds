#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

MODE="${1:-test}"
ZIG_BIN="${ZIG:-zig}"
BUILD_DIR="${BUILD_DIR:-/tmp/bn_ci_build}"
DIST_ZIP="${DIST_ZIP:-$ROOT/dist/BathroomNeeds-LARP-0.8.0.zip}"

run_tests() {
    echo "==> Running offline test suites (-Wall -Wextra -Werror)..."
    mkdir -p "$BUILD_DIR"
    gcc -std=c11 -O2 -Wall -Wextra -Werror \
        tests/test_needs.c source/needs.c source/state.c \
        -lm -o "$BUILD_DIR/test_needs"
    "$BUILD_DIR/test_needs"

    gcc -std=c11 -O2 -Wall -Wextra -Werror \
        tests/test_host.c source/plugin.c source/needs.c source/state.c \
        source/hud.c source/tracking.c source/clothing.c source/reactions.c \
        -lm -o "$BUILD_DIR/test_host"
    "$BUILD_DIR/test_host"

    g++ -std=c++20 -O2 -Wall -Wextra -Werror -Isource \
        tests/test_shape.cpp -o "$BUILD_DIR/test_shape"
    "$BUILD_DIR/test_shape"
    echo "==> All 3 offline test suites PASSED."
}

build_plugin() {
    echo "==> Cross-compiling mods/BathroomNeeds.asi (with built-in standalone garment engine) using $ZIG_BIN..."
    mkdir -p "$BUILD_DIR/obj"
    "$ZIG_BIN" dlltool -m i386:x86-64 -d source/ViceHook.def -l "$BUILD_DIR/ViceHook.lib"
    local c_objs=()
    for src in source/plugin.c source/needs.c source/state.c source/hud.c \
               source/tracking.c source/clothing.c source/reactions.c source/windows.c; do
        local obj="$BUILD_DIR/obj/$(basename "${src%.c}").o"
        "$ZIG_BIN" cc -target x86_64-windows-gnu -std=c11 -O2 -Wall -Wextra -Werror \
            -c "$src" -o "$obj"
        c_objs+=("$obj")
    done
    local cpp_obj="$BUILD_DIR/obj/garment_standalone.o"
    "$ZIG_BIN" c++ -fms-extensions -fno-sanitize=all -D_CRT_SECURE_NO_WARNINGS \
        -target x86_64-windows-gnu -std=c++17 -Isource -O2 -Wall -Wextra -Werror \
        -c source/garment_standalone.cpp -o "$cpp_obj"
    "$ZIG_BIN" c++ -target x86_64-windows-gnu -shared -O2 -s \
        "${c_objs[@]}" "$cpp_obj" \
        "$BUILD_DIR/ViceHook.lib" -lwinmm -lkernel32 -o mods/BathroomNeeds.asi
    ls -lh mods/BathroomNeeds.asi
}

build_kerosene() {
    local ksrc="${KEROSENE_SRC:-}"
    if [[ -z "$ksrc" || ! -f "$ksrc/src/version.h" ]]; then
        echo "ERROR: Set KEROSENE_SRC=/path/to/ACDevkit/Kerosene (commit ed2c0613067c97b11d9ae04e0d80580c20121819)." >&2
        exit 1
    fi
    echo "==> Cross-compiling optional Shape/Kerosene.asi with $ZIG_BIN..."
    rm -rf "$BUILD_DIR/kero_build"
    ZIG="$ZIG_BIN" python3 Shape/rebuild.py "$ksrc" "$BUILD_DIR/kero_build"
    cp "$BUILD_DIR/kero_build/Kerosene.asi" Shape/Kerosene.asi
    ls -lh Shape/Kerosene.asi
}

verify_binaries() {
    echo "==> Verifying PE32+ x64 headers, exports, imports, and zero PED::*WETNESS* hashes..."
    python3 - <<'PY'
import struct
from pathlib import Path

bn = Path('mods/BathroomNeeds.asi').read_bytes()
assert bn[:2] == b'MZ'
pe_off = struct.unpack_from('<I', bn, 0x3C)[0]
assert bn[pe_off:pe_off+4] == b'PE\0\0'
assert struct.unpack_from('<H', bn, pe_off+4)[0] == 0x8664

for s in (b'kerosene_addon_info', b'kerosene_addon_init', b'kerosene_addon_shutdown',
          b'createTexture', b'drawImage', b'splat_yellow.png', b'splat_brown.png',
          b'Standalone 1.0.2.1 garment runtime ready',
          'WetAccidentKey'.encode('utf-16-le'),
          'HoldKey'.encode('utf-16-le'),
          'DesperationMinigame'.encode('utf-16-le')):
    assert s in bn, f'Missing {s!r} in BathroomNeeds.asi'

for bad_dll in (b'libstdc++-6.dll', b'libgcc_s_seh-1.dll', b'libwinpthread-1.dll'):
    assert bad_dll not in bn, f'Unexpected dynamic runtime dependency {bad_dll!r} in BathroomNeeds.asi!'

for h in (0x150500A642E44E63, 0x8F175D3406300A44, 0xF84ACFE64AB7A1B6,
          0x255BC181638DF889, 0x44CB6447D2571AA0):
    assert struct.pack('<Q', h) not in bn, f'Banned PED wetness hash {hex(h)} in BathroomNeeds.asi!'

assert struct.pack('<Q', 0xAFADFAD6264CE4B9) in bn, 'Missing CAM::SHAKE_GAMEPLAY_CAM hash'
assert not Path('mods/BathroomNeeds/voices/a').exists(), 'AI voice folder voices/a still exists!'
assert not Path('mods/BathroomNeeds/voices/b').exists(), 'AI voice folder voices/b still exists!'

kpath = Path('Shape/Kerosene.asi')
if kpath.exists():
    kero = kpath.read_bytes()
    assert kero[:2] == b'MZ'
    kpe = struct.unpack_from('<I', kero, 0x3C)[0]
    assert kero[kpe:kpe+4] == b'PE\0\0'
    assert struct.unpack_from('<H', kero, kpe+4)[0] == 0x8664
    for s in (b'KEROSENE-VERSION:0.12.1-alpha+bn6:', b'bn6 tint: restored bare pants',
              b'bn6 guard: caught SEH fault in bnMeshTick'):
        assert s in kero, f'Missing {s!r} in Kerosene.asi'
print('==> Binary verification PASSED!')
PY
}

package_zip() {
    echo "==> Packaging $DIST_ZIP..."
    mkdir -p "$(dirname "$DIST_ZIP")"
    rm -f "$DIST_ZIP"
    zip -rq "$DIST_ZIP" \
        README.txt CREDITS.txt BUILD.txt AGENTS.md \
        mods/BathroomNeeds.asi mods/BathroomNeeds.ini \
        mods/BathroomNeeds/fx/ \
        mods/BathroomNeeds/voices/ \
        Shape/ source/ tests/ scripts/ \
        -x "*.o" "*.obj" "*.pyc" "__pycache__/*"
    unzip -t "$DIST_ZIP" | tail -n 3
    ls -lh "$DIST_ZIP"
}

case "$MODE" in
    test)     run_tests ;;
    plugin)   run_tests; build_plugin; verify_binaries ;;
    kerosene) build_kerosene; verify_binaries ;;
    all)      run_tests; build_plugin; build_kerosene; verify_binaries; package_zip ;;
    *)
        echo "Usage: $0 {test|plugin|kerosene|all}" >&2
        exit 2
        ;;
esac
