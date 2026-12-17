# infinity_kit: the UI kit lifted from mkw-recomp v0.1.26 (runtime/ui/kit, MIT). Pure: no SDL, no files.
add_library(infinity_kit STATIC
    ui/kit/pads/kit_pads.cpp
    ui/kit/text/kit_doc.cpp
    ui/kit/text/kit_fonts_data.cpp
    ui/kit/text/kit_icons.cpp
    ui/kit/text/kit_text.cpp
    ui/kit/theme/kit_theme.cpp
    ui/kit/theme/kit_theme_file.cpp
    ui/kit/widgets/kit_gallery.cpp
    ui/kit/widgets/kit_layers.cpp
    ui/kit/widgets/kit_ui.cpp
    ui/kit/widgets/kit_widgets.cpp)
target_include_directories(infinity_kit PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/kit/pads
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/kit/text
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/kit/theme
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/kit/widgets)
target_compile_options(infinity_kit PRIVATE -Wno-c23-extensions)
target_link_libraries(infinity_kit PUBLIC imgui)

# infinity_core: everything without a window (state, files, network, games). Never includes SDL or the kit.
add_library(infinity_core STATIC
    core/i18n/TextCatalog.cpp
    core/config/IniFile.cpp
    core/games/GameDescriptor.cpp
    core/games/SetupProtocols.cpp
    core/identity/NplnIdentity.cpp
    core/identity/QrCode.cpp
    core/identity/SignInService.cpp
    core/log/Log.cpp
    core/platform/Paths.cpp
    core/system/Archive.cpp
    core/system/Download.cpp
    core/system/Sha256.cpp)
if(WIN32)
    target_sources(infinity_core PRIVATE core/system/HttpStream_win.cpp)
    target_link_libraries(infinity_core PRIVATE winhttp)
else()
    target_sources(infinity_core PRIVATE core/system/HttpStream_posix.cpp)
    target_link_libraries(infinity_core PRIVATE dl)
endif()
target_include_directories(infinity_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(infinity_core PUBLIC npln PRIVATE yyjson miniz_amalgamated)
infinity_warnings(infinity_core)

# infinity_ui: the window, input, navigation and pages.
add_library(infinity_ui STATIC
    ui/host/SdlHost.cpp
    ui/host/SdlInput.cpp
    ui/nav/PageRegistry.cpp
    ui/nav/PageStack.cpp
    ui/pages/GalleryPage.cpp
    ui/pages/HomePage.cpp
    ui/pages/SignInPage.cpp)
target_include_directories(infinity_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(infinity_ui PUBLIC infinity_core infinity_kit SDL3::SDL3-static)
infinity_warnings(infinity_ui)

# The parts of the app the tests reach (command line).
add_library(infinity_app_logic STATIC app/CommandLine.cpp)
target_include_directories(infinity_app_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
infinity_warnings(infinity_app_logic)

add_executable(infinity-launcher WIN32
    app/Application.cpp
    app/EmbeddedData.cpp
    app/main.cpp)
target_compile_definitions(infinity-launcher PRIVATE INFINITY_VERSION="${PROJECT_VERSION}")
target_link_libraries(infinity-launcher PRIVATE infinity_ui infinity_app_logic)
infinity_warnings(infinity-launcher)
infinity_static_runtime(infinity-launcher)
set_target_properties(infinity-launcher PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

