/* SPDX-License-Identifier: MIT */
#ifndef VITAGXM_BENCH_COMMON_H
#define VITAGXM_BENCH_COMMON_H

#include <vitagxm/vitagxm_math.h>
#include <psp2/power.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

#define BENCH_WARMUP_FRAMES  30u
#define BENCH_MEASURE_FRAMES 180u
#define BENCH_TOTAL_FRAMES   (BENCH_WARMUP_FRAMES + BENCH_MEASURE_FRAMES)
#define BENCH_FBO_DRAWS      32u
#define BENCH_MAIN_DRAWS     1000u
#define BENCH_TOTAL_DRAWS    (BENCH_FBO_DRAWS + BENCH_MAIN_DRAWS)

typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
} BenchVert;

static const BenchVert kBenchCubeVerts[24] = {
    { -1, -1,  1,   0,  0,  1,  0, 1 }, {  1, -1,  1,   0,  0,  1,  1, 1 },
    {  1,  1,  1,   0,  0,  1,  1, 0 }, { -1,  1,  1,   0,  0,  1,  0, 0 },
    {  1, -1, -1,   0,  0, -1,  0, 1 }, { -1, -1, -1,   0,  0, -1,  1, 1 },
    { -1,  1, -1,   0,  0, -1,  1, 0 }, {  1,  1, -1,   0,  0, -1,  0, 0 },
    {  1, -1,  1,   1,  0,  0,  0, 1 }, {  1, -1, -1,   1,  0,  0,  1, 1 },
    {  1,  1, -1,   1,  0,  0,  1, 0 }, {  1,  1,  1,   1,  0,  0,  0, 0 },
    { -1, -1, -1,  -1,  0,  0,  0, 1 }, { -1, -1,  1,  -1,  0,  0,  1, 1 },
    { -1,  1,  1,  -1,  0,  0,  1, 0 }, { -1,  1, -1,  -1,  0,  0,  0, 0 },
    { -1,  1,  1,   0,  1,  0,  0, 1 }, {  1,  1,  1,   0,  1,  0,  1, 1 },
    {  1,  1, -1,   0,  1,  0,  1, 0 }, { -1,  1, -1,   0,  1,  0,  0, 0 },
    { -1, -1, -1,   0, -1,  0,  0, 1 }, {  1, -1, -1,   0, -1,  0,  1, 1 },
    {  1, -1,  1,   0, -1,  0,  1, 0 }, { -1, -1,  1,   0, -1,  0,  0, 0 },
};

static const uint16_t kBenchCubeIndices[36] = {
     0,  1,  2,   0,  2,  3,   4,  5,  6,   4,  6,  7,
     8,  9, 10,   8, 10, 11,  12, 13, 14,  12, 14, 15,
    16, 17, 18,  16, 18, 19,  20, 21, 22,  20, 22, 23,
};

static inline void bench_lock_clocks(void) {
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
}

static inline uint32_t *bench_make_checker_128(void) {
    uint32_t *pix = (uint32_t *)malloc(128u * 128u * sizeof(uint32_t));
    if (!pix) return NULL;
    for (uint32_t y = 0; y < 128u; ++y) {
        for (uint32_t x = 0; x < 128u; ++x) {
            int dark = (((x >> 4) ^ (y >> 4)) & 1u) != 0u;
            uint32_t r = dark ? 40u  : 235u;
            uint32_t g = dark ? 155u : 245u;
            uint32_t b = dark ? 235u : 255u;
            pix[y * 128u + x] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
    }
    return pix;
}

/* Precompute per-cube static grid positions so both benchmarks do identical math */
typedef struct {
    float x, z;
    float tint[4];
} BenchCubePos;

static inline void bench_init_grid(BenchCubePos out[BENCH_MAIN_DRAWS]) {
    for (uint32_t i = 0; i < BENCH_MAIN_DRAWS; ++i) {
        uint32_t gx = i % 40u;
        uint32_t gz = i / 40u;
        out[i].x = ((float)gx - 19.5f) * 1.35f;
        out[i].z = ((float)gz - 12.0f) * 1.35f;
        out[i].tint[0] = 0.40f + 0.60f * ((float)gx / 39.0f);
        out[i].tint[1] = 0.40f + 0.60f * ((float)gz / 24.0f);
        out[i].tint[2] = 0.95f;
        out[i].tint[3] = 1.0f;
    }
}

#endif /* VITAGXM_BENCH_COMMON_H */
