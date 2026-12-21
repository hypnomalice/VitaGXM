# SPDX-License-Identifier: MIT
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

add_executable(vitagxm_2d_sprites main.c)
set_target_properties(vitagxm_2d_sprites PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
)
target_compile_options(vitagxm_2d_sprites PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(vitagxm_2d_sprites PRIVATE
    VitaGXM::VitaGXM
    SceCtrl_stub
)

vita_create_self(vitagxm_2d_sprites.self vitagxm_2d_sprites)
vita_create_vpk(VitaGXM_2DSprites.vpk VGXM00004 vitagxm_2d_sprites.self
    VERSION 01.00
    NAME "VitaGXM 2D Sprites"
)
