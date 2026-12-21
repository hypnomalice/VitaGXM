# SPDX-License-Identifier: MIT
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(SHADOW_SHADER_BANK "${CMAKE_CURRENT_BINARY_DIR}/shadow_shaders.gxb")
vitagxm_pack_shaders(
    OUTPUT "${SHADOW_SHADER_BANK}"
    SHADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow_depth_v.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow_depth_f.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow_lit_v.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow_lit_f.gxp"
)
add_custom_target(vitagxm_shadow_shaders DEPENDS "${SHADOW_SHADER_BANK}")

add_executable(vitagxm_shadow main.c)
add_dependencies(vitagxm_shadow vitagxm_shadow_shaders)
set_target_properties(vitagxm_shadow PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)
target_compile_options(vitagxm_shadow PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(vitagxm_shadow PRIVATE
    VitaGXM::VitaGXM
    SceCtrl_stub
)

vita_create_self(vitagxm_shadow.self vitagxm_shadow)
vita_create_vpk(VitaGXM_Shadow.vpk VGXM00003 vitagxm_shadow.self
    VERSION 01.00
    NAME "VitaGXM Shadow Map"
    FILE "${SHADOW_SHADER_BANK}" "shadow_shaders.gxb"
)
