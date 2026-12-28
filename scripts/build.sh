#!/bin/bash
# build.sh: everything for the console, from the recompiled C to dist/switch/drilldozer.
set -e
cd "$(dirname "$0")/.."; . tools/env.sh
T="$DKP/tools/bin"
(cd rs && CARGO_TARGET_DIR="$ROOT/build/rs-nx" RUSTFLAGS="-C relocation-model=pic -C target-cpu=cortex-a57 -C target-feature=-strict-align" \
    cargo build --release -p dozer-core --no-default-features --features nx --target aarch64-unknown-none)
bash scripts/pic-core.sh build/rs-nx/aarch64-unknown-none/release/libdozer_core.a build/libdozer_core_nx.a
bash scripts/shaders.sh build/romfs/shaders
nx_cmake -S switch -B build/nx-game -DDOZER_GAME_ONLY=OFF -DDOZER_CORE="$ROOT/build/libdozer_core_nx.a" > /dev/null
"$NINJA_W" -C build/nx-game
"$T/nacptool.exe" --create "Re-Dozer" "lemasterxa5" "1.0.0" build/drilldozer.nacp
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/icon.ps1 "$ROOT/${ICON:-assets/icon.png}" "$ROOT/build/icon.jpg"
out=dist/switch/drilldozer; mkdir -p "$out"
"$T/elf2nro.exe" build/nx-game/drilldozer.elf "$out/drilldozer.nro" --icon=build/icon.jpg --nacp=build/drilldozer.nacp --romfsdir=build/romfs
ls -la "$out"
