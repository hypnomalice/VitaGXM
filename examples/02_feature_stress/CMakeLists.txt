# SPDX-License-Identifier: MIT
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(STRESS_SHADER_BANK "${CMAKE_CURRENT_BINARY_DIR}/shaders.gxb")
vitagxm_pack_shaders(
    OUTPUT "${STRESS_SHADER_BANK}"
    SHADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/../01_textured_cube/shaders/cube_v.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/../01_textured_cube/shaders/cube_f.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/../01_textured_cube/shaders/quad_v.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/../01_textured_cube/shaders/quad_f.gxp"
)
add_custom_target(vitagxm_stress_shaders DEPENDS "${STRESS_SHADER_BANK}")

add_executable(vitagxm_stress main.c)
add_dependencies(vitagxm_stress vitagxm_stress_shaders)
set_target_properties(vitagxm_stress PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)
target_compile_options(vitagxm_stress PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(vitagxm_stress PRIVATE
    VitaGXM::VitaGXM
    SceCtrl_stub
)

vita_create_self(vitagxm_stress.self vitagxm_stress)
vita_create_vpk(VitaGXM_Stress.vpk VGXM00002 vitagxm_stress.self
    VERSION 01.00
    NAME "VitaGXM Feature Stress"
    FILE "${STRESS_SHADER_BANK}" "shaders.gxb"
)
