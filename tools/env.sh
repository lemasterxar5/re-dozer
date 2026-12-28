# source tools/env.sh: where the tools are. Any of these can be set beforehand.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -W 2>/dev/null || pwd)"
export DKP="${DKP:-C:/devkitPro}"
export DEVKITPRO="$DKP"   # libnx/switch.specs reads it
CMAKE_W="${CMAKE_W:-cmake}"
NINJA_W="${NINJA_W:-ninja}"
UAM="${UAM:-$DKP/tools/bin/uam.exe}"
nx_cmake() { "$CMAKE_W" -G Ninja -DCMAKE_MAKE_PROGRAM="$NINJA_W" -DCMAKE_SYSTEM_NAME=Generic -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_BUILD_TYPE=None -DCMAKE_C_COMPILER="$DKP/devkitA64/bin/aarch64-none-elf-gcc.exe" \
  -DCMAKE_CXX_COMPILER="$DKP/devkitA64/bin/aarch64-none-elf-g++.exe" -DCMAKE_AR="$DKP/devkitA64/bin/aarch64-none-elf-ar.exe" \
  -DCMAKE_RANLIB="$DKP/devkitA64/bin/aarch64-none-elf-ranlib.exe" -DDKP="$DKP" "$@"; }
