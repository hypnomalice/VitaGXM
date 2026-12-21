# VitaGXM vs vitaGL Hardware Benchmark (1,032 Draws / Frame)

Reproducible apples-to-apples benchmark comparing **VitaGXM (Pure MIT)** against **vitaGL** on real PlayStation Vita hardware.

## Methodology
- **Hardware:** Retail PlayStation Vita, clocks locked identically via `scePowerSet*ClockFrequency`: **444 MHz ARM / 222 MHz Bus / 222 MHz GPU / 166 MHz Xbar**.
- **Memory & Surface Config:** Native `960x544`, VSync OFF, MSAA OFF, `32 MiB` CDRAM pool, `16 MiB` LPDDR/RAM pool.
- **Workload per frame (`1,032` indexed draw calls):**
  - **Pass 1:** `32` lit textured cubes into a `320x184` offscreen FBO (color + depth).
  - **Pass 2:** `1,000` lit textured cubes (`40x25` grid) on the `960x544` swapchain.
  - Identical 24-vertex / 36-index cube VBO+IBO, `128x128` RGBA8 checker texture, identical Cg shaders (`cube_v.cg` / `cube_f.cg`), and identical NEON `vitagxm_math.h` matrix math on CPU.
  - Every draw updates `u_mvp` (`float4x4`), `u_model` (`float4x4`), and `u_tint` (`float4`).
- **Timing window:** `30` warmup frames discarded, followed by `180` measured steady-state frames. Cold boot is measured separately from `main()` entry to the end of frame 0.

## Measured Results (Real PS Vita Hardware)

| Metric | **VitaGXM (Pure MIT)** | **vitaGL** | Comparison |
|---|---:|---:|---|
| **Uncapped FPS** (180-frame avg) | **267.71 FPS** | 169.31 FPS | **+58.1% (1.58x faster)** |
| **Frame time** (`avg_frame_ms`) | **3.735 ms** | 5.906 ms | **-36.8% lower** |
| **CPU draw submission** (`avg_submit_ms`) | **3.480 ms** | 5.780 ms | **-39.8% lower** |
| **CPU cost per draw** (`us_per_draw`) | **3.373 us** | 5.601 us | **1.66x faster per draw** |
| **Cold boot to frame 0** | **603.28 ms** | 948.16 ms | **-36.4% faster startup** |
| **Newlib heap used** (`mallinfo().uordblks`) | **6 KiB** | 10,950 KiB | **~1,825x lower heap** |
| **VPK size** | **80.3 KiB** (`82,253 B`) | 412.0 KiB (`421,857 B`) | **5.1x smaller VPK** |
| **Runtime `libshacccg.suprx` needed** | **No** | Yes | Zero external plugin |
| **License** | **MIT** | GPL-3.0 / LGPL-3.0 stack | Permissive MIT |

*Note:* `Bench_VitaGXM` loads precompiled `.gxb` shaders while `Bench_VitaGL` compiles the identical Cg source at startup; shader compilation happens once before frame 0 (affecting cold boot only, not the 180-frame steady-state measurement).

## Reproduce on Your Vita

```bash
cmake -B build \
  -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake \
  -DVITA_RENDERER_SDK=/path/to/vitagl-prefix
cmake --build build -j
```

Install `build/Bench_VitaGXM.vpk` (`VGXMB1001`) and `build/Bench_VitaGL.vpk` (`VGXMB1002`), run each (both auto-exit after 210 frames), and read:
- `ux0:data/vitagxm_bench/vitagxm.txt`
- `ux0:data/vitagxm_bench/vitagl.txt`
