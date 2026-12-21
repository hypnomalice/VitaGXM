include("${VITASDK}/share/vita.cmake" REQUIRED)

add_executable(vitagxm_cube main.c)
set_target_properties(vitagxm_cube PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)
target_compile_options(vitagxm_cube PRIVATE -Wall -Wextra -Wno-unused-parameter -O2)
target_link_libraries(vitagxm_cube PRIVATE
    VitaGXM::VitaGXM
    SceCtrl_stub
    ScePower_stub
    SceIofilemgr_stub
)

vita_create_self(vitagxm_cube.self vitagxm_cube UNSAFE)
vita_create_vpk(VitaGXM_Cube.vpk VGXM00001 vitagxm_cube.self
    VERSION 00.10
    NAME "VitaGXM Cube Demo"
)
