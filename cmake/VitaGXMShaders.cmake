# SPDX-License-Identifier: MIT
# Pack precompiled PS Vita .gxp shaders into a VitaGXM binary shader bank (.gxb).
find_package(Python3 COMPONENTS Interpreter QUIET)

set(_VITAGXM_PACK_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/../tools/vgxm_pack_bank.py")
if(NOT EXISTS "${_VITAGXM_PACK_SCRIPT}")
    set(_VITAGXM_PACK_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/vgxm_pack_bank.py")
endif()

function(vitagxm_pack_shaders)
    cmake_parse_arguments(ARG "" "OUTPUT" "SHADERS" ${ARGN})
    if(NOT ARG_OUTPUT OR NOT ARG_SHADERS)
        message(FATAL_ERROR "vitagxm_pack_shaders requires OUTPUT <file> and SHADERS <files...>")
    endif()
    if(NOT Python3_EXECUTABLE)
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
    endif()
    add_custom_command(
        OUTPUT "${ARG_OUTPUT}"
        COMMAND "${Python3_EXECUTABLE}" "${_VITAGXM_PACK_SCRIPT}" "${ARG_OUTPUT}" ${ARG_SHADERS}
        DEPENDS "${_VITAGXM_PACK_SCRIPT}" ${ARG_SHADERS}
        COMMENT "Packing VitaGXM shader bank ${ARG_OUTPUT}"
        VERBATIM
    )
endfunction()
