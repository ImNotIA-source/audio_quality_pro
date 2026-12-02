cmake_minimum_required(VERSION 3.20)
project(AudioQualityPro LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ─── Build type ───────────────────────────────────────────────────────
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# ─── Windows-specific ─────────────────────────────────────────────────
if(WIN32)
    add_definitions(-DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX)
    set(CMAKE_WIN32_EXECUTABLE ON)  # GUI app, no console
endif()

# ─── FFmpeg (via vcpkg) ───────────────────────────────────────────────
# Pointe directement vers l'installation vcpkg du triple choisi
# (contourne le wrapper find_package de vcpkg qui bloque)
# Défaut : liaison DYNAMIQUE (triple x64-windows, DLL) → conforme LGPL
# (l'utilisateur peut remplacer les DLL par sa propre version de FFmpeg).
# Option statique (à ne distribuer qu'avec fichiers objet de re-liation) :
#   -DAQP_FFMPEG_TRIPLE=x64-windows-static
set(AQP_FFMPEG_TRIPLE "x64-windows" CACHE STRING "vcpkg FFmpeg triple: x64-windows (DLL) ou x64-windows-static (statique)")
set(VCPKG_ROOT "C:/Users/laure/vcpkg" CACHE PATH "vcpkg root")
set(VCPKG_INSTALLED_DIR "${VCPKG_ROOT}/installed/${AQP_FFMPEG_TRIPLE}" CACHE PATH "vcpkg install dir")
list(APPEND CMAKE_MODULE_PATH "${VCPKG_INSTALLED_DIR}/share/ffmpeg")
list(APPEND CMAKE_PREFIX_PATH "${VCPKG_INSTALLED_DIR}")

find_package(FFMPEG REQUIRED)

# ─── Source files ─────────────────────────────────────────────────────
set(SOURCES
    src/main.c
    src/gui.c
    src/gui_about.c
    src/gui_table.c
    src/gui_spectrogram.c
    src/gui_dialogs.c
    src/audio_decode.c
    src/dsp_fft.c
    src/dsp_metrics.c
    src/dsp_problems.c
    src/dsp_butterworth.c
    src/spectrogram.c
    src/scoring.c
    src/parallel.c
    src/export.c
    src/utils.c
    lib/kissfft/kiss_fft.c
)

set(HEADERS
    src/audio_quality.h
    src/gui.h
    src/audio_decode.h
    src/dsp_fft.h
    src/dsp_metrics.h
    src/dsp_problems.h
    src/dsp_butterworth.h
    src/spectrogram.h
    src/scoring.h
    src/parallel.h
    src/export.h
    src/utils.h
    src/palettes.h
)

# ─── Executable ───────────────────────────────────────────────────────
add_executable(audio_quality_pro WIN32 ${SOURCES} ${HEADERS} icon.rc)

# ─── Include directories ──────────────────────────────────────────────
target_include_directories(audio_quality_pro PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/kissfft
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/stb
    ${FFMPEG_INCLUDE_DIRS}
)

# ─── Compile definitions ──────────────────────────────────────────────
target_compile_definitions(audio_quality_pro PRIVATE
    _CRT_SECURE_NO_WARNINGS
    STB_IMAGE_WRITE_IMPLEMENTATION
)

# ─── Link directories ─────────────────────────────────────────────────
target_link_directories(audio_quality_pro PRIVATE ${FFMPEG_LIBRARY_DIRS})

# ─── Link libraries ───────────────────────────────────────────────────
target_link_libraries(audio_quality_pro PRIVATE
    ${FFMPEG_LIBRARIES}
    gdi32
    comctl32
    comdlg32
    uuid
    ole32
    oleaut32
    version
    winmm
    shlwapi
)

# ─── Copie des DLL FFmpeg à côté de l'exe (build dynamique, LGPL) ───
if(AQP_FFMPEG_TRIPLE STREQUAL "x64-windows")
    file(GLOB AQP_FFMPEG_DLLS
        "${VCPKG_INSTALLED_DIR}/bin/avcodec-*.dll"
        "${VCPKG_INSTALLED_DIR}/bin/avformat-*.dll"
        "${VCPKG_INSTALLED_DIR}/bin/avutil-*.dll"
        "${VCPKG_INSTALLED_DIR}/bin/swresample-*.dll"
        "${VCPKG_INSTALLED_DIR}/bin/swscale-*.dll"
        "${VCPKG_INSTALLED_DIR}/bin/avfilter-*.dll"
        "${VCPKG_INSTALLED_DIR}/bin/avdevice-*.dll")
    add_custom_command(TARGET audio_quality_pro POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AQP_FFMPEG_DLLS}
                $<TARGET_FILE_DIR:audio_quality_pro>
        COMMENT "Copie des DLL FFmpeg (LGPL, build dynamique) à côté de l'exécutable")
endif()

# ─── Release optimizations ────────────────────────────────────────────
target_compile_options(audio_quality_pro PRIVATE
    $<$<AND:$<C_COMPILER_ID:MSVC>,$<CONFIG:Release>>:/O2 /GL /Gy /utf-8>
    $<$<AND:$<C_COMPILER_ID:MSVC>,$<CONFIG:Debug>>:/Od /utf-8>
)
target_link_options(audio_quality_pro PRIVATE
    $<$<AND:$<C_COMPILER_ID:MSVC>,$<CONFIG:Release>>:/LTCG /OPT:REF /OPT:ICF>
)

# ─── Install ──────────────────────────────────────────────────────────
install(TARGETS audio_quality_pro DESTINATION .)

message(STATUS "AudioQualityPro CMake configured.")
message(STATUS "FFmpeg libraries: ${FFMPEG_LIBRARIES}")
message(STATUS "FFmpeg includes:  ${FFMPEG_INCLUDE_DIRS}")
