# SPDX-License-Identifier: MIT
# Compile and pack PS Vita Cg / .gxp shaders into VitaGXM binary shader banks (.gxb).
find_package(Python3 COMPONENTS Interpreter QUIET)

set(_vgxm_pack_candidate "${CMAKE_CURRENT_LIST_DIR}/../tools/vgxm_pack_bank.py")
if(NOT EXISTS "${_vgxm_pack_candidate}")
    set(_vgxm_pack_candidate "${CMAKE_CURRENT_LIST_DIR}/vgxm_pack_bank.py")
endif()
set(_VITAGXM_PACK_SCRIPT "${_vgxm_pack_candidate}" CACHE INTERNAL "Path to vgxm_pack_bank.py" FORCE)

set(_vgxm_bake_candidate "${CMAKE_CURRENT_LIST_DIR}/../tools/bake_remote.py")
if(NOT EXISTS "${_vgxm_bake_candidate}")
    set(_vgxm_bake_candidate "${CMAKE_CURRENT_LIST_DIR}/bake_remote.py")
endif()
set(_VITAGXM_BAKE_SCRIPT "${_vgxm_bake_candidate}" CACHE INTERNAL "Path to bake_remote.py" FORCE)

set(VITAGXM_BAKER_HOST "$ENV{VITAGXM_BAKER_HOST}" CACHE STRING
    "Optional PS Vita LAN IP running VitaGXM Shader Baker (port 9099) for automatic .cg compilation")
find_program(VITAGXM_PSP2CGC_EXECUTABLE NAMES psp2cgc psp2cgc.exe)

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

# Compile .cg shaders into .gxp files using either local psp2cgc (if found) or LAN VitaGXM Shader Baker
# (if VITA_HOST or VITAGXM_BAKER_HOST is set). If neither is configured, uses pre-baked sibling .gxp files.
function(vitagxm_compile_shaders)
    cmake_parse_arguments(ARG "" "OUTPUT_VAR;OUT_DIR;VITA_HOST" "SHADERS" ${ARGN})
    if(NOT ARG_OUTPUT_VAR OR NOT ARG_SHADERS)
        message(FATAL_ERROR "vitagxm_compile_shaders requires OUTPUT_VAR <var> and SHADERS <files...>")
    endif()
    if(NOT ARG_OUT_DIR)
        set(ARG_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/vgxm_gxp")
    endif()
    set(_host "${ARG_VITA_HOST}")
    if(NOT _host)
        set(_host "${VITAGXM_BAKER_HOST}")
    endif()

    set(_outs "")
    foreach(_cg IN LISTS ARG_SHADERS)
        get_filename_component(_stem "${_cg}" NAME_WE)
        get_filename_component(_dir  "${_cg}" DIRECTORY)
        if(_host OR VITAGXM_PSP2CGC_EXECUTABLE)
            if(NOT Python3_EXECUTABLE)
                find_package(Python3 COMPONENTS Interpreter REQUIRED)
            endif()
            set(_gxp "${ARG_OUT_DIR}/${_stem}.gxp")
            set(_bake_args "--out" "${ARG_OUT_DIR}")
            if(_host)
                list(APPEND _bake_args "--host" "${_host}")
            else()
                list(APPEND _bake_args "--psp2cgc" "${VITAGXM_PSP2CGC_EXECUTABLE}")
            endif()
            add_custom_command(
                OUTPUT "${_gxp}"
                COMMAND "${Python3_EXECUTABLE}" "${_VITAGXM_BAKE_SCRIPT}" ${_bake_args} "${_cg}"
                DEPENDS "${_VITAGXM_BAKE_SCRIPT}" "${_cg}"
                COMMENT "Baking VitaGXM shader ${_stem}.gxp"
                VERBATIM
            )
            list(APPEND _outs "${_gxp}")
        elseif(EXISTS "${_dir}/${_stem}.gxp")
            list(APPEND _outs "${_dir}/${_stem}.gxp")
        else()
            message(FATAL_ERROR
                "No pre-baked ${_dir}/${_stem}.gxp found and neither VITAGXM_BAKER_HOST nor psp2cgc is configured.")
        endif()
    endforeach()
    set(${ARG_OUTPUT_VAR} "${_outs}" PARENT_SCOPE)
endfunction()
