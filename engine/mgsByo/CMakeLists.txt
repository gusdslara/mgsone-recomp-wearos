# mgsByo -- bring your own ROM: the player's device prepares, translates and
# binds its own Metal Gear Solid disc (C++ ports of the desktop scripts), then
# compiles the C translation with libtcc into a sealed object cache.

include(${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/tinycc/tinycc.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/generated.cmake)
set(MGS_BYO_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
mgsbyo_generate("${CMAKE_CURRENT_SOURCE_DIR}/.." "${MGS_BYO_GENERATED_DIR}")

add_library(mgsByo_lib
    src/disc.cpp
    src/overlay_catalog.cpp
    src/prepare_native.cpp
    src/decomp_bridges.cpp
    src/pipeline.cpp
    src/translation_cache.cpp
)

target_include_directories(mgsByo_lib
    PUBLIC include ${CMAKE_CURRENT_SOURCE_DIR}/../ps1Runtime/include
           ${MGS_BYO_GENERATED_DIR})

target_link_libraries(mgsByo_lib
    PUBLIC
        fmt::fmt
        toml11::toml11
        ps1Analyzer_lib
        ps1Recomp_lib
        tcc
)

add_executable(mgsPrepare src/main.cpp)
target_link_libraries(mgsPrepare PRIVATE mgsByo_lib)
