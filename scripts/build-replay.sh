#!/bin/bash
# build-replay.sh: build/replay.nro, the same program with buttons read from replay.pad (tests only).
set -e
cd "$(dirname "$0")/.."; . tools/env.sh
"$NINJA_W" -C build/nx-game -t commands drilldozer.elf | tr -d '\r' | tr '\\' '/' > build/cmds.txt
c=$(grep -- '-c .*source/main\.cpp$' build/cmds.txt | sed 's/-D__SWITCH__/-D__SWITCH__ -DDOZER_REPLAY/; s/main\.cpp\.obj/main_replay.o/g')
l=$(grep -- '-o drilldozer\.elf' build/cmds.txt | sed 's/^.*cd \. && \(.*\) && cd \..*$/\1/; s/main\.cpp\.obj/main_replay.o/; s/-o drilldozer\.elf/-o replay.elf/; s/drilldozer\.map/replay.map/')
cd build/nx-game; eval "$c"; eval "$l"; cd ../..
"$DKP/tools/bin/elf2nro.exe" build/nx-game/replay.elf build/replay.nro --nacp=build/drilldozer.nacp --romfsdir=build/romfs > /dev/null
ls -la build/replay.nro
