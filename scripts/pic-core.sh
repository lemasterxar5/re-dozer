#!/bin/bash
# pic-core.sh <in.a> <out.a>: Rust's prebuilt core/alloc keep pointer tables in
# read-only sections, which a relocatable NRO cannot fix up at load time. Move
# those sections to .data.rel.ro, where the loader may write.
set -e
cd "$(dirname "$0")/.."; . tools/env.sh
T="$DKP/devkitA64/bin/aarch64-none-elf"
"$T-objdump.exe" -r "$1" | awk '/^RELOCATION RECORDS FOR/{s=$4; gsub(/[\[\]:\r]/,"",s)} /R_AARCH64_ABS64/ && s ~ /^\.rodata/ {print s}' | sort -u |
    awk '{print "--rename-section \"" $0 "=.data.rel.ro" substr($0,8) ",alloc,load,data,contents\""}' > build/pic-core.args
"$T-objcopy.exe" @build/pic-core.args "$1" "$2"
echo "$(wc -l < build/pic-core.args) sections moved"
