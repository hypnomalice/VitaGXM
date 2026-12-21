# SPDX-License-Identifier: MIT
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(CUBE_SHADER_BANK "${CMAKE_CURRENT_BINARY_DIR}/shaders.gxb")
vitagxm_pack_shaders(
    OUTPUT "${CUBE_SHADER_BANK}"
    SHADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cube_v.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cube_f.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/quad_v.gxp"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/quad_f.gxp"
)
add_custom_target(vitagxm_cube_shaders DEPENDS "${CUBE_SHADER_BANK}")

add_executable(vitagxm_cube main.c)
add_dependencies(vitagxm_cube vitagxm_cube_shaders)
set_target_properties(vitagxm_cube PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)
target_compile_options(vitagxm_cube PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(vitagxm_cube PRIVATE
    VitaGXM::VitaGXM
    SceCtrl_stub
)

vita_create_self(vitagxm_cube.self vitagxm_cube)
vita_create_vpk(VitaGXM_Cube.vpk VGXM00001 vitagxm_cube.self
    VERSION 01.00
    NAME "VitaGXM Cube Demo"
    FILE "${CUBE_SHADER_BANK}" "shaders.gxb"
)
