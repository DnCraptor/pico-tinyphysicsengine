cmake_minimum_required(VERSION 3.22)

include(pico_sdk_import.cmake)

if(NOT PICO_BOARD)
    set(PICO_BOARD pico CACHE STRING "Pico board")
endif()

project(pico-tinyphysicsengine-mos C CXX ASM)
pico_sdk_init()

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Location of the murmulator-os tree (API headers and elf2mez tool).
#
# The repository can either be placed inside murmulator-os/apps/ or cloned next
# to murmulator-os.  Any other location can be selected with -DMOS_ROOT=...
if(NOT MOS_ROOT)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../api/m-os-api.h")
        get_filename_component(MOS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../murmulator-os/api/m-os-api.h")
        get_filename_component(MOS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../murmulator-os" ABSOLUTE)
    elseif(DEFINED ENV{MOS_ROOT} AND EXISTS "$ENV{MOS_ROOT}/api/m-os-api.h")
        file(TO_CMAKE_PATH "$ENV{MOS_ROOT}" MOS_ROOT)
    else()
        message(FATAL_ERROR
            "murmulator-os was not found. Clone it next to this repository "
            "or pass -DMOS_ROOT=/path/to/murmulator-os")
    endif()
endif()

if(NOT EXISTS "${MOS_ROOT}/api/m-os-api.h")
    message(FATAL_ERROR "MOS_ROOT='${MOS_ROOT}' does not contain api/m-os-api.h")
endif()

set(MOS_API_DIR "${MOS_ROOT}/api")

include("${MOS_ROOT}/tools/mez.cmake")

# Internal render resolution.  The default 160x120 gives 2x2 screen pixels per
# rendered pixel on the 320x240 output.  For a slower/stronger pixel look use
# 80x60 or 64x64; 320x240 gives one screen pixel per rendered pixel.
set(TPE_MOS_WIDTH 160 CACHE STRING "Internal render width (max 320)")
set(TPE_MOS_HEIGHT 120 CACHE STRING "Internal render height (max 240)")

option(TPE_MOS_DEBUG_LOG "Write startup/video/frame diagnostics to /tpe_debug.txt on the SD card" OFF)

configure_file(memmap.ld.in memmap.ld @ONLY)

function(add_tpe_app TARGET SOURCE)
    add_executable(${TARGET}
        ${SOURCE}
        mos/mos_platform.c
    )

    # The M-OS API headers intentionally redefine keywords such as "switch"
    # and produce many warnings under GCC; keep them confined to this file.
    set_source_files_properties(mos/mos_platform.c PROPERTIES COMPILE_OPTIONS "-w")

    target_include_directories(${TARGET} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/mos"
        "${MOS_API_DIR}"
    )

    target_compile_definitions(${TARGET} PRIVATE
        MOS_SCREEN_WIDTH=${TPE_MOS_WIDTH}
        MOS_SCREEN_HEIGHT=${TPE_MOS_HEIGHT}
        TPE_MOS_DEBUG_LOG=$<BOOL:${TPE_MOS_DEBUG_LOG}>
    )

    pico_set_linker_script(${TARGET} "${CMAKE_CURRENT_BINARY_DIR}/memmap.ld")
    pico_set_program_name(${TARGET} "murmulator-os application: ${TARGET}")
    pico_set_program_version(${TARGET} "1.0")

    # M-OS applications are relocatable ELF objects converted to MEZ.
    target_link_options(${TARGET} PRIVATE
        -Xlinker --print-memory-usage
        -r
    )

    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${TARGET} PRIVATE
            -fno-jump-tables
            -fno-exceptions
            -fno-unwind-tables
            -fno-asynchronous-unwind-tables
            -Wall
            -Wextra
            -Wno-unused-parameter
            -Wno-sign-compare
            -Wno-missing-field-initializers
            -Wno-unused-variable
            -Wno-unused-but-set-variable
        )
    endif()

    set_target_properties(${TARGET} PROPERTIES OUTPUT_NAME "${TARGET}")
    add_mez_output(${TARGET} "${CMAKE_BINARY_DIR}/${TARGET}.mez")
endfunction()

add_tpe_app(tpe_cubes mos/mos_cubes.c)
add_tpe_app(tpe_car mos/mos_car.c)
