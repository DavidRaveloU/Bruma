cmake_minimum_required(VERSION 3.20)
project(Bruma LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(Bruma WIN32
    src/main.cpp
    src/gfx/surface.cpp
    src/bar/bar.cpp
)

target_compile_definitions(Bruma PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
)

target_compile_options(Bruma PRIVATE /W4 /utf-8 /permissive-)

target_link_libraries(Bruma PRIVATE
    d3d11 dxgi dcomp d2d1 dwrite dwmapi user32 gdi32 ole32 shell32
)

if (MSVC)
    target_compile_options(Bruma PRIVATE /EHsc)
endif()

set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT Bruma)
