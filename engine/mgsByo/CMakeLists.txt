# mgsByo -- bring your own ROM: the player's device prepares, translates and
# binds its own Metal Gear Solid disc (C++ ports of the desktop scripts).

add_library(mgsByo_lib
    src/disc.cpp
    src/overlay_catalog.cpp
    src/prepare_native.cpp
    src/decomp_bridges.cpp
    src/pipeline.cpp
)

target_include_directories(mgsByo_lib PUBLIC include)

target_link_libraries(mgsByo_lib
    PUBLIC
        fmt::fmt
        toml11::toml11
        ps1Analyzer_lib
        ps1Recomp_lib
)

add_executable(mgsPrepare src/main.cpp)
target_link_libraries(mgsPrepare PRIVATE mgsByo_lib)
