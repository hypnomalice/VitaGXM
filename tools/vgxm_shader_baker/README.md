# VitaGXM On-Device `.cg -> .gxp` Shader Baker

VitaGXM ships **100% pure-MIT** when built with `VITAGXM_ENABLE_RUNTIME_CG=OFF` (precompiled `.gxp` shaders packed into `.gxb` banks via `vitagxm_pack_shaders()`).

Because no open-source desktop `.cg -> .gxp` compiler exists for PowerVR SGX543 USSE bytecode, this optional developer utility compiles your `.cg` shaders **once on your PS Vita** into `.gxp` binaries that you can then check into your repository or pack into `.gxb` banks — keeping your shipping game pure-MIT with zero runtime shader compilation stalls and zero `libshacccg.suprx` requirement for end users.

## Workflow

1. Build `VitaGXM_ShaderBaker.vpk` (requires `vitaShaRK` + `SceShaccCgExt` on your dev machine only):
   ```bash
   cmake -B build-baker \
     -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake \
     -DVITAGXM_VITASHARK_PREFIX=/path/to/vitashark-prefix
   cmake --build build-baker -j
   ```
2. Install `VitaGXM_ShaderBaker.vpk` on your PS Vita (with `ur0:data/libshacccg.suprx` installed on your dev Vita).
3. Copy your `.cg` shader sources to `ux0:data/vgxm_baker/in/` using the stage naming suffixes:
   - Vertex shaders: `*_v.cg`, `*_vs.cg`, `*_vert.cg`, or `*.vert.cg`
   - Fragment shaders: `*_f.cg`, `*_fs.cg`, `*_frag.cg`, or `*.frag.cg`
4. Launch **VitaGXM Shader Baker** on your Vita.
   - Every `.cg` file is compiled and validated against `sceGxmProgramCheck` + `sceGxmShaderPatcherRegisterProgram`.
   - Compiled binaries are written to `ux0:data/vgxm_baker/out/<stem>.gxp`.
   - Full log is written to `ux0:data/vgxm_baker/log.txt`.
5. Copy `ux0:data/vgxm_baker/out/*.gxp` back to your PC and pack them with `vitagxm_pack_shaders()` in CMake!
