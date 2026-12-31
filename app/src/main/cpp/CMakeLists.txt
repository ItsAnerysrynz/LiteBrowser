cmake_minimum_required(VERSION 3.22.1)
project(liteengine C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_library(liteengine SHARED lite_engine.c dom.c css.c layout.c renderer.c image_bridge.c js_bridge.c)
option(LITE_WITH_QUICKJS "Build vendored QuickJS" OFF)
option(LITE_WITH_FREETYPE "Build vendored FreeType" OFF)

# QuickJS upstream source is optional. Copy the official source files into
# external/quickjs before enabling this option.
if(LITE_WITH_QUICKJS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/quickjs/quickjs.c")
    set(QJS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/quickjs")
    add_library(litequickjs STATIC
        ${QJS_DIR}/quickjs.c ${QJS_DIR}/libregexp.c ${QJS_DIR}/libunicode.c
        ${QJS_DIR}/cutils.c ${QJS_DIR}/libbf.c)
    target_include_directories(litequickjs PUBLIC ${QJS_DIR})
    target_compile_definitions(litequickjs PRIVATE CONFIG_VERSION="2025-09-13")
    target_compile_definitions(liteengine PRIVATE LITE_WITH_QUICKJS=1)
    target_include_directories(liteengine PRIVATE ${QJS_DIR})
    target_link_libraries(liteengine litequickjs m)
endif()

# FreeType is also optional and must be supplied in external/freetype.
if(LITE_WITH_FREETYPE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/freetype/CMakeLists.txt")
    set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
    add_subdirectory(external/freetype)
    target_compile_definitions(liteengine PRIVATE LITE_WITH_FREETYPE=1)
    target_link_libraries(liteengine freetype)
endif()

find_library(log-lib log)
find_library(jnigraphics-lib jnigraphics)
target_link_libraries(liteengine ${log-lib} ${jnigraphics-lib} m)
target_compile_options(liteengine PRIVATE -Wall -Wextra -Wno-unused-parameter)
