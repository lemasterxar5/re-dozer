// Runtime header for the recompiled Drill Dozer code.
//
// The first ten members of RtApi are gba-recomp's own ABI (crates/gba-core/src/
// capi.rs). The rest is a direct view of the machine: work RAM, ROM and the
// clock are touched inline here, and everything with a side effect (I/O, video
// memory, SRAM, events that are due) still goes through the hardware model.
#pragma once
#include <stdint.h>
#include <string.h>

// One 8 MB window of the guest address space. base is null where an access has
// to go through the hardware model.
typedef struct { uint8_t* base; uint64_t mask; } RtWindow;

typedef struct RtApi {
    uint32_t (*interp_one)(void*);
    uint32_t (*read8)(void*, uint32_t);
    uint32_t (*read16)(void*, uint32_t);
    uint32_t (*read32)(void*, uint32_t);
    void (*write8)(void*, uint32_t, uint32_t);
    void (*write16)(void*, uint32_t, uint32_t);
    void (*write32)(void*, uint32_t, uint32_t);
    void (*tick)(void*, uint32_t);
    uint32_t (*guard)(void*, uint32_t, uint32_t, uint64_t);
    uint32_t (*chain_gate)(void*);
    const RtWindow* rd;   // indexed by address >> 23
    const RtWindow* wr;
    uint64_t* clock;
    const uint64_t* deadline;
    const uint8_t* iwram;
} RtApi;
typedef struct { uint32_t key; uint32_t (*fn)(const RtApi*, void*); } RcgBlock;

#define RT_INLINE static inline __attribute__((always_inline))
#define RT_UNLIKELY(x) __builtin_expect(!!(x), 0)

// Guest accesses emitted by the recompiler are already aligned to their width,
// so an access never straddles the end of a mirrored block.
#define RT_LOAD(T, p) ({ T v_; memcpy(&v_, (p), sizeof v_); v_; })
#define RT_STORE(T, p, x) do { T v_ = (T)(x); memcpy((p), &v_, sizeof v_); } while (0)

#define RT_READ(name, T)                                                                   \
    RT_INLINE uint32_t rt_##name(const RtApi* a, void* m, uint32_t ad) {                   \
        const RtWindow* w = a->rd + (ad >> 23);                                            \
        if (RT_UNLIKELY(!w->base)) return a->name(m, ad);                                  \
        return RT_LOAD(T, w->base + (ad & w->mask));                                                             \
    }
RT_READ(read8, uint8_t)
RT_READ(read16, uint16_t)
RT_READ(read32, uint32_t)

#define RT_WRITE(name, T)                                                                  \
    RT_INLINE void rt_##name(const RtApi* a, void* m, uint32_t ad, uint32_t v) {           \
        const RtWindow* w = a->wr + (ad >> 23);                                            \
        if (RT_UNLIKELY(!w->base)) a->name(m, ad, v);                                      \
        else RT_STORE(T, w->base + (ad & w->mask), v);                                                            \
    }
RT_WRITE(write8, uint8_t)
RT_WRITE(write16, uint16_t)
RT_WRITE(write32, uint32_t)

RT_INLINE void rt_tick(const RtApi* a, void* m, uint32_t n) {
    const uint64_t t = *a->clock + n;
    if (RT_UNLIKELY(t >= *a->deadline)) a->tick(m, n);
    else *a->clock = t;
}

// Work-RAM code is translated from a snapshot: run it only while the bytes in
// RAM are still the ones that were translated.
RT_INLINE uint32_t rt_same(const RtApi* a, uint32_t ad, const void* want, uint32_t len) {
    return memcmp(a->iwram + (ad & 0x7FFFu), want, len) == 0;
}

static inline uint32_t ror32(uint32_t v, uint32_t n) {
    n &= 31u;
    return n ? (v >> n) | (v << (32u - n)) : v;
}
static inline void f_nz(uint32_t* c, uint32_t r) {
    c[16] = (c[16] & 0x3FFFFFFFu) | (r & 0x80000000u) | ((r == 0u) ? 0x40000000u : 0u);
}
static inline void f_c(uint32_t* c, uint32_t v) {
    c[16] = (c[16] & ~0x20000000u) | (v ? 0x20000000u : 0u);
}
static inline uint32_t op_adds(uint32_t* c, uint32_t a, uint32_t b, uint32_t cin) {
    uint64_t w = (uint64_t)a + (uint64_t)b + (uint64_t)cin;
    uint32_t r = (uint32_t)w;
    c[16] = (c[16] & 0x0FFFFFFFu)
        | (r & 0x80000000u) | ((r == 0u) ? 0x40000000u : 0u)
        | ((w >> 32) ? 0x20000000u : 0u)
        | (((((~(a ^ b)) & (a ^ r)) >> 31) & 1u) ? 0x10000000u : 0u);
    return r;
}
static inline void f_nz64(uint32_t* c, uint64_t r) {
    c[16] = (c[16] & 0x3FFFFFFFu) | ((uint32_t)(r >> 32) & 0x80000000u)
        | ((r == 0u) ? 0x40000000u : 0u);
}
