cmake_minimum_required(VERSION 3.22)

# Target platform selector:
#   pico  - RP2040 (Cortex-M0+), murmulator-os (M-OS 0.x, M-API 27/28)
#   pico2 - RP2350 (Cortex-M33, hardware divider), murmulator-os2 (M-OS2)
set(TPE_MOS_PLATFORM "" CACHE STRING "Target platform: pico (RP2040 / murmulator-os) or pico2 (RP2350 / murmulator-os2)")
set_property(CACHE TPE_MOS_PLATFORM PROPERTY STRINGS pico pico2)

# Inside an apps/ directory the platform can be inferred from the tree.
if(NOT TPE_MOS_PLATFORM)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../api/m-os-api-math.c")
        set(TPE_MOS_PLATFORM "pico2")
    else()
        set(TPE_MOS_PLATFORM "pico")
    endif()
endif()

if(NOT TPE_MOS_PLATFORM MATCHES "^(pico|pico2)$")
    message(FATAL_ERROR "TPE_MOS_PLATFORM must be 'pico' or 'pico2' (got '${TPE_MOS_PLATFORM}')")
endif()

if(TPE_MOS_PLATFORM STREQUAL "pico2")
    set(TPE_MOS_PICO2 1)
    set(_default_width 320)
    set(_default_height 240)
    set(PICO_BOARD pico2 CACHE STRING "Pico board" FORCE)

    # Use the locally installed picotool package when present, instead of
    # asking the Pico SDK to download and build picotool from source.
    if(NOT picotool_DIR)
        if(WIN32)
            set(_pico_home "$ENV{USERPROFILE}")
        else()
            set(_pico_home "$ENV{HOME}")
        endif()
        set(_picotool_hint "${_pico_home}/.pico-sdk/picotool/2.2.0/picotool")
        if(EXISTS "${_picotool_hint}/picotoolConfig.cmake")
            set(picotool_DIR "${_picotool_hint}" CACHE PATH "Directory containing picotoolConfig.cmake")
        endif()
    endif()
else()
    set(TPE_MOS_PICO2 0)
    set(_default_width 160)
    set(_default_height 120)
    set(PICO_BOARD pico CACHE STRING "Pico board" FORCE)
endif()

include(pico_sdk_import.cmake)

project(pico-tinyphysicsengine-mos C CXX ASM)
pico_sdk_init()

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Location of the murmulator-os / murmulator-os2 tree (API and elf2mez tool).
# It can be placed inside <tree>/apps/, cloned next to this repository, or
# selected explicitly with -DMOS_ROOT=...
if(NOT MOS_ROOT)
    if(TPE_MOS_PICO2)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../api/m-os-api-math.c")
            set(_mos_candidate "${CMAKE_CURRENT_SOURCE_DIR}/../..")
        elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../murmulator-os2/api/m-os-api-math.c")
            set(_mos_candidate "${CMAKE_CURRENT_SOURCE_DIR}/../murmulator-os2")
        elseif(DEFINED ENV{MOS_ROOT} AND EXISTS "$ENV{MOS_ROOT}/api/m-os-api-math.c")
            file(TO_CMAKE_PATH "$ENV{MOS_ROOT}" _mos_candidate)
        endif()
    else()
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../api/m-os-api-math.h")
            set(_mos_candidate "${CMAKE_CURRENT_SOURCE_DIR}/../..")
        elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../murmulator-os/api/m-os-api-math.h")
            set(_mos_candidate "${CMAKE_CURRENT_SOURCE_DIR}/../murmulator-os")
        elseif(DEFINED ENV{MOS_ROOT} AND EXISTS "$ENV{MOS_ROOT}/api/m-os-api-math.h")
            file(TO_CMAKE_PATH "$ENV{MOS_ROOT}" _mos_candidate)
        endif()
    endif()

    if(NOT _mos_candidate)
        if(TPE_MOS_PICO2)
            message(FATAL_ERROR
                "murmulator-os2 was not found for platform 'pico2'. Clone it next "
                "to this repository or pass -DMOS_ROOT=/path/to/murmulator-os2")
        else()
            message(FATAL_ERROR
                "murmulator-os was not found for platform 'pico'. Clone it next "
                "to this repository or pass -DMOS_ROOT=/path/to/murmulator-os")
        endif()
    endif()
    get_filename_component(MOS_ROOT "${_mos_candidate}" ABSOLUTE)
endif()

if(NOT EXISTS "${MOS_ROOT}/api/m-os-api.h")
    message(FATAL_ERROR "MOS_ROOT='${MOS_ROOT}' does not contain api/m-os-api.h")
endif()
if(TPE_MOS_PICO2)
    if(NOT EXISTS "${MOS_ROOT}/api/m-os-api-math.c")
        message(FATAL_ERROR
            "MOS_ROOT='${MOS_ROOT}' is not murmulator-os2 (api/m-os-api-math.c is missing)")
    endif()
else()
    if(NOT EXISTS "${MOS_ROOT}/api/m-os-api-math.h")
        message(FATAL_ERROR
            "MOS_ROOT='${MOS_ROOT}' is not murmulator-os (api/m-os-api-math.h is missing)")
    endif()
endif()

set(MOS_API_DIR "${MOS_ROOT}/api")

include("${MOS_ROOT}/tools/mez.cmake")

# Internal render resolution.  RP2040 defaults to 160x120 (2x2 screen pixels
# per rendered pixel); RP2350 defaults to native 320x240 (1x1) and uses the
# Cortex-M33 hardware integer divider. Both can be overridden from CMake.
set(TPE_MOS_WIDTH ${_default_width} CACHE STRING "Internal render width (max 320)")
set(TPE_MOS_HEIGHT ${_default_height} CACHE STRING "Internal render height (max 240)")

option(TPE_MOS_DEBUG_LOG "Write startup/video/frame diagnostics to /tpe_debug.txt on the SD card" OFF)

configure_file(memmap.ld.in memmap.ld @ONLY)

function(add_tpe_app TARGET SOURCE)
    add_executable(${TARGET}
        ${SOURCE}
        mos/mos_platform.c
    )

    # The M-OS API headers intentionally redefine keywords such as "switch"
    # and produce many warnings under GCC; keep them confined to API-facing
    # files.
    set_source_files_properties(mos/mos_platform.c PROPERTIES COMPILE_OPTIONS "-w")

    if(TPE_MOS_PICO2)
        target_sources(${TARGET} PRIVATE
            mos/mos_api_runtime.c
            "${MOS_API_DIR}/m-os-api-math.c"
        )
        set_source_files_properties(
            mos/mos_api_runtime.c "${MOS_API_DIR}/m-os-api-math.c"
            PROPERTIES COMPILE_OPTIONS "-w"
        )
    endif()

    target_include_directories(${TARGET} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/mos"
        "${MOS_API_DIR}"
    )

    if(TPE_MOS_PICO2)
        target_include_directories(${TARGET} PRIVATE
            "${MOS_ROOT}/freertos_config"
            "${MOS_ROOT}/api/FreeRTOS"
        )
    endif()

    target_compile_definitions(${TARGET} PRIVATE
        MOS_SCREEN_WIDTH=${TPE_MOS_WIDTH}
        MOS_SCREEN_HEIGHT=${TPE_MOS_HEIGHT}
        TPE_MOS_PLATFORM_PICO2=${TPE_MOS_PICO2}
        TPE_MOS_DEBUG_LOG=$<BOOL:${TPE_MOS_DEBUG_LOG}>
    )

    if(TPE_MOS_PICO2)
        # M-OS2 2.5.x provides API v30 and 2.6.x provides API v31; request the
        # older v30 surface (all functions used here exist since v27/v30).
        target_compile_definitions(${TARGET} PRIVATE MOS_REQUIRED_API_VERSION=30)
    endif()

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
        if(TPE_MOS_PICO2)
            # M33 has plenty of Flash/RAM and a hardware divider; prefer speed
            # over minimum code size at native 320x240.
            target_compile_options(${TARGET} PRIVATE -O2)
        endif()
    endif()

    set_target_properties(${TARGET} PROPERTIES OUTPUT_NAME "${TARGET}")
    add_mez_output(${TARGET} "${CMAKE_BINARY_DIR}/${TARGET}.mez")
endfunction()

add_tpe_app(tpe_cubes mos/mos_cubes.c)
add_tpe_app(tpe_car mos/mos_car.c)
