#!/bin/bash
# Compile the shaders with uam (devkitPro's, or $UAM) into $1 (a romfs shader folder).
set -e
cd "$(dirname "$0")/.."; . tools/env.sh
out="$1"; mkdir -p "$out" build/glsl
stage() { # name stage source [define]
    awk -v def="$4" 'NR==1{print; if(def!="")print "#define " def; next} /^\/\/@PPU@/{while((getline l < "switch/shaders/ppu.glsl")>0)print l; next} {print}' \
        "switch/shaders/$3" > "build/glsl/$1.glsl"
    "$UAM" -s "$2" -o "$out/$1.dksh" "build/glsl/$1.glsl"
}
stage sprite_v vert sprite.vert.glsl
stage sprite_f frag sprite.frag.glsl
stage window_f frag sprite.frag.glsl SPRITE_WINDOW
stage screen_v vert screen.vert.glsl
stage compose_f frag compose.frag.glsl
stage layers_f frag layers.frag.glsl
stage relief_rows_f frag relief.frag.glsl RELIEF_ROWS
stage relief_f frag relief.frag.glsl
stage grain_f frag grain.frag.glsl
stage rows_f frag reach.frag.glsl REACH_ROWS
stage reach_f frag reach.frag.glsl
stage start_f frag start.frag.glsl
stage tiles_f frag tiles.frag.glsl
stage flat_f frag flat.frag.glsl
stage voxel_f frag voxel.frag.glsl
stage voxel_flat_f frag voxel.frag.glsl VOXEL_FLAT
stage voxel_front_f frag voxel.frag.glsl VOXEL_FRONT
stage voxel_wall_f frag voxel.frag.glsl VOXEL_WALL
stage tiles0_v vert tiles.vert.glsl "KIND 0u"
stage tiles1_v vert tiles.vert.glsl "KIND 1u"
stage tiles2_v vert tiles.vert.glsl "KIND 2u"
stage tiles3_v vert tiles.vert.glsl "KIND 3u"
stage final_f frag sprite.frag.glsl SPRITE_FINAL
stage present_f frag present.frag.glsl
stage ui_v vert ui.vert.glsl
stage ui_f frag ui.frag.glsl
