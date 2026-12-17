# Dear ImGui 1.91.9 as mkw-recomp v0.1.26 ships it (runtime/third_party/imgui), with its small text patches
# (marked "mkw-recomp:" in imgui_draw.cpp). The launcher uses it as a drawing layer only.
add_library(imgui STATIC
    imgui.cpp
    imgui_draw.cpp
    imgui_tables.cpp
    imgui_widgets.cpp
    backends/imgui_impl_sdl3.cpp
    backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(imgui SYSTEM PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC SDL3::SDL3-static)
