cmake_minimum_required(VERSION 3.20)

# ============================================================================
# YOUR_GAME_NAME - Static Recompilation
#
# Copy this template to your game project root and customize:
#   1. Change the project name below
#   2. Set XBOXRECOMP_DIR to where you cloned xboxrecomp
#   3. Adjust source file lists as you add game-specific code
#   4. Add any game-specific compile definitions or link libraries
# ============================================================================

project(narc_recomp C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Common definitions
add_compile_definitions(
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

# ── xboxrecomp toolkit ──────────────────────────────────────────
#
# Option A: xboxrecomp as a subdirectory (simplest)
#   Place xboxrecomp/ next to your game project and use a relative path.
#
# Option B: find_package (if you install xboxrecomp system-wide)
#   find_package(xboxrecomp REQUIRED)
#
# Adjust this path to point to your xboxrecomp clone:
set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../xboxrecomp" CACHE PATH
    "Path to the xboxrecomp toolkit root directory")

# Add xboxrecomp as a subdirectory -- this builds all 6 runtime libraries
# and provides the 'xboxrecomp' umbrella target to link against.
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

# ── Recompiled game executable ──────────────────────────────────

# Collect generated recompiled code.
# The recomp pipeline outputs files into src/recomp/gen/.
# With --split 1000, you get gen_0000.c, gen_0001.c, etc.
# CONFIGURE_DEPENDS so re-running the recompiler picks up added/removed files
# without a manual re-configure. A plain GLOB is evaluated once at configure
# time, so a newly generated file (an extra chunk, recomp_stubs_unresolved.c)
# is silently left out of the build and shows up as unresolved externals.
# NARC_GEN_DIR: another generated tree (a traced or experimental regen made
# with tools\regen_narc.ps1 -GenDir) built without touching src/recomp/gen.
set(NARC_GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen" CACHE PATH
    "Directory of the generated (translated) code")
file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "${NARC_GEN_DIR}/*.c")

# Core game sources
set(GAME_SOURCES
    src/recomp_manual.c
    src/native/narc_native.c   # native replacements (src/native/native.txt)
    src/narc_boot.c            # the boot sequence every host shares
)
if(WIN32)
    list(APPEND GAME_SOURCES src/main.c src/narc.rc)   # WinMain, crash handler, icon
else()
    list(APPEND GAME_SOURCES src/main_port.c)          # Linux (headless) and the Vita
endif()

# The recomp pipeline also generates a dispatch header and function declarations.
# These are included by the generated .c files:
#   src/recomp/gen/recomp_funcs.h    - extern declarations for all recompiled functions
#   src/recomp/recomp_dispatch.h     - binary search dispatch table
#   src/recomp/recomp_types.h        - register model, ICALL macros, MEM helpers

if(WIN32)
    set(NARC_EXE_KIND WIN32)
endif()
add_executable(${PROJECT_NAME} ${NARC_EXE_KIND}
    ${GAME_SOURCES}
    ${RECOMP_GEN_SOURCES}
)

# NARC_NATIVE_X87_FLOAT: the native replacements' x87-derived math in float
# instead of double (src/native/narc_native_math.h): faster where doubles are
# slow, at a few ULP from the lifted code (RECOMP_NATIVE_DIFF measures it).
option(NARC_NATIVE_X87_FLOAT "Native replacements compute x87 math in float" OFF)
if(NARC_NATIVE_X87_FLOAT)
    set_source_files_properties(src/native/narc_native.c PROPERTIES COMPILE_DEFINITIONS NARC_NATIVE_X87_FLOAT)
endif()

# Link against the xboxrecomp umbrella target (all 6 runtime libraries)
target_link_libraries(${PROJECT_NAME} PRIVATE xboxrecomp)

# Include paths for generated recomp headers
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp
    ${NARC_GEN_DIR}   # recomp_types.h for src/native
    ${XBOXRECOMP_DIR}/include
)

# Windows SDK libraries needed at link time
if(WIN32)
target_link_libraries(${PROJECT_NAME} PRIVATE
    d3d11
    dxgi
    dxguid
    $<IF:$<BOOL:${MINGW}>,xinput1_4,xinput>   # see src/input/CMakeLists.txt
    winmm
    # Lets the fault handler resolve the host RIP back to the generated
    # function's symbol, i.e. to the guest function that faulted.
    dbghelp
)
endif()

# MSVC-specific: large address aware, increase section limit for big generated files
if(MSVC)
    target_link_options(${PROJECT_NAME} PRIVATE
        /LARGEADDRESSAWARE
        # Symbol addresses (public and static) per object file, so a profile of
        # a build without a PDB can still be attributed to source files.
        /MAP
    )
    # The generated code files can be very large. Increase object file section limit.
    target_compile_options(${PROJECT_NAME} PRIVATE /bigobj)
endif()

# ── PS Vita (vitasdk) ───────────────────────────────────────────
#
#   cmake -S <narc-recomp> -B ~/narc-vita/build #         -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake -DCMAKE_BUILD_TYPE=Release
#   make -C ~/narc-vita/build            -> narc.vpk (title NARC00001)
#
# The guest block (128 MB), --opt code with RO_ASSUME_NO_PC24, all natives on,
# the null GPU; data, saves and log under ux0:data/NARC00001/ (main_port.c).
if(VITA)
    include("${VITASDK}/share/vita.cmake" REQUIRED)
    target_compile_definitions(${PROJECT_NAME} PRIVATE RO_ASSUME_NO_PC24)
    target_compile_options(${PROJECT_NAME} PRIVATE -ffp-contract=off -mfpu=neon -mfloat-abi=hard -Wno-unused)
    # every allocation is counted (plat_vita.c); the frame log shows the rate
    target_link_options(${PROJECT_NAME} PRIVATE
        -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free)
    # the log and the status screen (src/vita_status.c): stdout and stderr go
    # straight to the card through sceIo, a line at a time
    target_sources(${PROJECT_NAME} PRIVATE src/vita_status.c)
    target_link_options(${PROJECT_NAME} PRIVATE
        -Wl,--wrap=printf -Wl,--wrap=fprintf -Wl,--wrap=vprintf -Wl,--wrap=vfprintf
        -Wl,--wrap=puts -Wl,--wrap=fputs -Wl,--wrap=fputc -Wl,--wrap=putchar
        -Wl,--wrap=fwrite -Wl,--wrap=fflush)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        SceLibKernel_stub SceKernelThreadMgr_stub SceSysmem_stub ScePower_stub
        SceCtrl_stub SceAudio_stub SceRtc_stub SceAppMgr_stub SceSysmodule_stub
        SceDisplay_stub m)
    # NARC00002 is the test build: its own bubble and its own data folder
    # (ux0:data/NARC00002/), so it installs beside NARC00001.
    set(NARC_VITA_TITLEID "NARC00001" CACHE STRING "Vita title ID; also names ux0:data/<id>/")
    set(VITA_TITLEID "${NARC_VITA_TITLEID}")
    if(NARC_VITA_TITLEID STREQUAL "NARC00001")
        set(VITA_APP_NAME "NARC")
    else()
        set(VITA_APP_NAME "NARC (${NARC_VITA_TITLEID})")
    endif()
    target_compile_definitions(${PROJECT_NAME} PRIVATE NARC_VITA_TITLEID="${NARC_VITA_TITLEID}")
    set(VITA_VERSION "01.00")
    # ATTRIBUTE2=12: the extended memory budget (the guest block alone is 128 MB)
    set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")
    vita_create_self(narc.self ${PROJECT_NAME} UNSAFE)
    # The bubble and LiveArea art (vita/sce_sys, drawn by tools/make_vita_art.ps1:
    # 8-bit palette PNGs, as the Vita wants). The test build's bubble is tagged.
    set(_art "${CMAKE_CURRENT_SOURCE_DIR}/vita/sce_sys")
    if(NARC_VITA_TITLEID STREQUAL "NARC00001")
        set(_icon "${_art}/icon0.png")
    else()
        set(_icon "${_art}/icon0_test.png")
    endif()
    vita_create_vpk(narc.vpk ${VITA_TITLEID} narc.self VERSION ${VITA_VERSION} NAME ${VITA_APP_NAME}
                    FILE ${_icon} sce_sys/icon0.png
                    FILE ${_art}/livearea/bg.png sce_sys/livearea/contents/bg.png
                    FILE ${_art}/livearea/startup.png sce_sys/livearea/contents/startup.png
                    FILE ${_art}/livearea/template.xml sce_sys/livearea/contents/template.xml)
endif()

# ── Game-specific additions ─────────────────────────────────────
#
# The exe looks for the disc files in a game folder beside it (or
# RECOMP_GAME_DIR). Each build output gets that folder as a junction to these.
set(NARC_GAME_FILES "${XBOXRECOMP_DIR}/game_files" CACHE PATH
    "NARC's disc files (default.xbe, Data), linked as <exe dir>/game")
if(WIN32)
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DLINK=$<TARGET_FILE_DIR:${PROJECT_NAME}>/game
            -DTARGET=${NARC_GAME_FILES} -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/link_game.cmake
    VERBATIM)
endif()

#
# Add any game-specific libraries, loaders, or custom renderers below.
# Examples:
#
# # Custom texture loader for your game's format
# target_sources(${PROJECT_NAME} PRIVATE src/texture_loader.c)
#
# # If your game uses RenderWare, you may need a RW bridge layer
# target_sources(${PROJECT_NAME} PRIVATE src/rw_bridge.c)
#
# # Additional compile definitions for debugging
# target_compile_definitions(${PROJECT_NAME} PRIVATE
#     ENABLE_ICALL_TRACE=1
#     VERBOSE_KERNEL_LOG=1
# )
