// C ABI of rs/dozer-core: the machine and the recompiled game.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "recomp_rt.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct Dozer Dozer;

typedef struct {
    uint64_t native_blocks;
    uint64_t fallback_steps;  // instructions no recompiled block covered
    uint32_t complete;
    uint32_t missing;
} DozerStats;

// One visible line as the PPU samples it at HBlank (gba-core's vcap::LineState).
typedef struct {
    uint16_t regs[44];  // display registers 0x00..0x57
    int32_t aff[4];     // BG2X BG2Y BG3X BG3Y accumulators, 19.8
    uint16_t pal, oam, vram;
    uint16_t aff_written;
} DozerLine;

typedef struct {
    const DozerLine* lines;    // 160
    const uint8_t* pal;        // 1 KB per version
    const uint8_t* oam;        // 1 KB per version
    const uint8_t* vram;       // 2 KB pages; version 0 is pages 0..47 in order
    const uint16_t* vram_map;  // 48 page indices per version
    uint32_t pal_versions, oam_versions, vram_pages, vram_versions;
} DozerVideo;

extern const RcgBlock dozer_blocks[];
extern const uint64_t dozer_blocks_count;

Dozer* dozer_create(const uint8_t* rom, size_t len, const RcgBlock* blocks, uint64_t count);
void dozer_destroy(Dozer*);
void dozer_run_frame(Dozer*, uint16_t keys, DozerStats* out);
uint64_t dozer_block_count(const Dozer*);
void dozer_video(const Dozer*, DozerVideo* out);
size_t dozer_audio(Dozer*, int16_t* out, size_t max_frames);  // 65536 Hz stereo
float dozer_rumble(Dozer*);
const uint8_t* dozer_save_ptr(const Dozer*);
size_t dozer_save_len(const Dozer*);
uint64_t dozer_save_writes(const Dozer*);
void dozer_load_save(Dozer*, const uint8_t* data, size_t len);
size_t dozer_save_state(Dozer*, uint8_t* out, size_t max);
uint32_t dozer_load_state(Dozer*, const uint8_t* data, size_t len);
uint32_t dozer_sleeping(const Dozer*);
uint8_t* dozer_ewram(Dozer*);
uint8_t* dozer_iwram(Dozer*);
const uint8_t* dozer_rom(const Dozer*);
size_t dozer_rom_len(const Dozer*);
size_t dozer_missing(const Dozer*, uint32_t* out, size_t max);
uint64_t dozer_state_hash(const Dozer*);
const uint16_t* dozer_soft_frame(const Dozer*);  // PC test bench only

#ifdef __cplusplus
}
#endif
