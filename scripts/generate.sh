#!/bin/bash
# generate.sh <your rom.gba>: translates your own copy of the game to generated/c.
# What it writes is part of the game: never share it.
set -e
rom="$(realpath "$1")"
cd "$(dirname "$0")/.."; . tools/env.sh
want=e6cc0b5212ab52d592b8ee6a536c228759fbf783c4da3b7bfe726099b2fc20b3
have="$(sha256sum < "$rom" | cut -d' ' -f1)"
[ "$have" = "$want" ] || { echo "This is not the European version (sha256 $want)"; exit 1; }
export CARGO_TARGET_DIR="$ROOT/build/rs-tool"
(cd rs && cargo build --profile tool -p dozer-recomp)
s=generated/seeds; mkdir -p generated/c
"$CARGO_TARGET_DIR/tool/dozer-recomp.exe" emit "$rom" --seeds $s/eur1.txt,$s/eur2.txt,$s/eur3.txt,$s/eur4.txt --unit 400000 --out generated/c
