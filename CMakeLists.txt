cmake_minimum_required(VERSION 3.16)
project(mpv-webos VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(CMAKE_CROSSCOMPILING)
    set(WEBOS_DEFAULT ON)
else()
    set(WEBOS_DEFAULT OFF)
endif()

option(WEBOS "Build for LG webOS TV target" ${WEBOS_DEFAULT})

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)

# SDL2 (from webosbrew sysroot or desktop)
pkg_check_modules(SDL2 REQUIRED sdl2)

# OpenGL ES 2.0 & EGL
find_library(GLESV2_LIB NAMES GLESv2 REQUIRED)
find_library(EGL_LIB NAMES EGL)

set(SOURCES
    src/main.c
    src/ndl_backend.c
    src/player.c
    src/subtitles.c
    src/usb_browser.c
    src/http_control.c
    src/gl_ui.c
)

add_executable(mpv-webos ${SOURCES})

# Use C++ linker when static HarfBuzz (C++) is linked, while compiling sources as C17
set_target_properties(mpv-webos PROPERTIES LINKER_LANGUAGE CXX)

target_include_directories(mpv-webos PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${SDL2_INCLUDE_DIRS}
)

target_compile_options(mpv-webos PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    ${SDL2_CFLAGS_OTHER}
)

target_compile_definitions(mpv-webos PRIVATE
    _POSIX_C_SOURCE=200809L
    _DEFAULT_SOURCE
)

if(WEBOS)
    target_compile_definitions(mpv-webos PRIVATE MPV_WEBOS_TARGET=1)
else()
    target_compile_definitions(mpv-webos PRIVATE MPV_WEBOS_TARGET=0)
endif()

set(DEPS_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/deps-prefix")
if(EXISTS "${DEPS_PREFIX}/lib/libavformat.a")
    message(STATUS "Using cross-compiled static dependencies in ${DEPS_PREFIX}")
    target_include_directories(mpv-webos PRIVATE "${DEPS_PREFIX}/include")

    # Link in dependency order (consumers before providers)
    foreach(dep_lib
        avformat avcodec swresample avutil
        ass fribidi harfbuzz freetype
        mbedtls mbedx509 mbedcrypto
    )
        if(EXISTS "${DEPS_PREFIX}/lib/lib${dep_lib}.a")
            target_link_libraries(mpv-webos PRIVATE "${DEPS_PREFIX}/lib/lib${dep_lib}.a")
        endif()
    endforeach()

    # In case any dependency (e.g. freetype/fribidi/zlib) came from sysroot instead of deps-prefix
    pkg_check_modules(FALLBACK_DEPS freetype2 fribidi harfbuzz zlib)
    if(FALLBACK_DEPS_FOUND)
        target_include_directories(mpv-webos PRIVATE ${FALLBACK_DEPS_INCLUDE_DIRS})
        target_link_directories(mpv-webos PRIVATE ${FALLBACK_DEPS_LIBRARY_DIRS})
        target_link_libraries(mpv-webos PRIVATE ${FALLBACK_DEPS_LIBRARIES})
    endif()

    if(EXISTS "${DEPS_PREFIX}/lib/libz.a")
        target_link_libraries(mpv-webos PRIVATE "${DEPS_PREFIX}/lib/libz.a")
    else()
        find_library(ZLIB_LIB z)
        if(ZLIB_LIB)
            target_link_libraries(mpv-webos PRIVATE ${ZLIB_LIB})
        endif()
    endif()
else()
    pkg_check_modules(FFMPEG REQUIRED libavformat libavcodec libavutil libswresample)
    pkg_check_modules(LIBASS REQUIRED libass)
    target_include_directories(mpv-webos PRIVATE ${FFMPEG_INCLUDE_DIRS} ${LIBASS_INCLUDE_DIRS})
    target_link_directories(mpv-webos PRIVATE ${FFMPEG_LIBRARY_DIRS} ${LIBASS_LIBRARY_DIRS})
    target_compile_options(mpv-webos PRIVATE ${FFMPEG_CFLAGS_OTHER} ${LIBASS_CFLAGS_OTHER})
    target_link_libraries(mpv-webos PRIVATE ${FFMPEG_LIBRARIES} ${LIBASS_LIBRARIES})
endif()

target_link_directories(mpv-webos PRIVATE ${SDL2_LIBRARY_DIRS})
target_link_libraries(mpv-webos PRIVATE
    ${SDL2_LIBRARIES}
    ${GLESV2_LIB}
    Threads::Threads
    dl
    m
)

if(EGL_LIB)
    target_link_libraries(mpv-webos PRIVATE ${EGL_LIB})
endif()

set_target_properties(mpv-webos PROPERTIES
    BUILD_WITH_INSTALL_RPATH TRUE
    INSTALL_RPATH "\$ORIGIN/lib"
)
