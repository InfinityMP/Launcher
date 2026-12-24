# infinity_kit: the UI kit lifted from mkw-recomp v0.1.26 (runtime/ui/kit, MIT). Pure: no SDL, no files.
add_library(infinity_kit STATIC
    ui/kit/pads/kit_pads.cpp
    ui/kit/text/kit_doc.cpp
    ui/kit/text/kit_fonts_data.cpp
    ui/kit/text/kit_icons.cpp
    ui/kit/text/kit_text.cpp
    ui/kit/text/kit_bidi.cpp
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
    core/settings/Settings.cpp
    core/online/OnlineStatus.cpp
    core/online/Endpoints.cpp
    core/online/ServerDirectory.cpp
    core/online/Untrusted.cpp
    core/online/ServerChoice.cpp
    core/online/Seats.cpp
    core/online/PortalApi.cpp
    core/online/GameCommunity.cpp
    core/online/RoomCommunity.cpp
    core/online/GameRecords.cpp
    core/online/PlayerProfiles.cpp
    core/online/PlayerReports.cpp
    core/settings/Ini.cpp
    core/games/PlayPreparation.cpp
    core/platform/Restart.cpp
    core/update/Releases.cpp
    core/drive/FileDrive.cpp
    core/update/SelfUpdate.cpp
    core/update/UpdatePackage.cpp
    core/update/UpdateInstall.cpp
    core/update/LatestReleases.cpp
    core/system/SystemStatus.cpp
    core/i18n/TextCatalog.cpp
    core/i18n/Languages.cpp
    core/i18n/Scripts.cpp
    core/i18n/GameTexts.cpp
    core/config/IniFile.cpp
    core/config/DataLocation.cpp
    core/games/ApprovedMods.cpp
    core/games/GameCatalog.cpp
    core/games/GameCommands.cpp
    core/games/GameDescriptor.cpp
    core/games/GameLibrary.cpp
    core/games/LiveLibrary.cpp
    core/games/ManifestRules.cpp
    core/games/GamePacks.cpp
    core/games/GamePackUpdates.cpp
    core/games/LibraryMove.cpp
    core/games/NewGames.cpp
    core/games/GameService.cpp
    core/games/GameSettings.cpp
    core/games/KeyBindings.cpp
    core/games/SettingText.cpp
    core/games/GameShelf.cpp
    core/games/InstallInspector.cpp
    core/games/Library.cpp
    core/games/Placeholders.cpp
    core/games/PlayerFiles.cpp
    core/games/PlaySession.cpp
    core/games/adapters/Mk8Online.cpp
    core/games/adapters/OpenSmash.cpp
    core/games/RecompLauncherLibrary.cpp
    core/games/RecompManifest.cpp
    core/games/NspExtractor.cpp
    core/games/SetupJob.cpp
    core/games/SetupPlanner.cpp
    core/games/RecompSupport.cpp
    core/games/SetupProtocols.cpp
    core/games/Uninstall.cpp
    core/identity/Friends.cpp
    core/identity/FriendsAnswer.cpp
    core/identity/LauncherAccounts.cpp
    core/identity/NplnIdentity.cpp
    core/identity/QrCode.cpp
    core/identity/SignInService.cpp
    core/log/Log.cpp
    core/platform/Paths.cpp
    core/platform/ChildEnvironment.cpp
    core/platform/SteamSession.cpp
    core/system/SteamInstalls.cpp
    core/system/Archive.cpp
    core/system/ArchiveReader.cpp
    core/system/Download.cpp
    core/system/FileTree.cpp
    core/system/Md5.cpp
    core/mods/GameBanana.cpp
    core/mods/ModArchive.cpp
    core/mods/ModInstall.cpp
    core/mods/ModJob.cpp
    core/mods/ModList.cpp
    core/mods/ModStore.cpp
    core/system/Runners.cpp
    core/system/Sha256.cpp)
# network shares (SMB): the address and form, the remembered shares, the ways to open one
target_sources(infinity_core PRIVATE core/shares/ShareAddress.cpp core/shares/SecretStore.cpp core/shares/ShareBook.cpp
    core/shares/ShareClient.cpp core/shares/ShareWords.cpp)
if(WIN32)
    target_sources(infinity_core PRIVATE core/shares/WindowsShares.cpp)
    target_link_libraries(infinity_core PRIVATE mpr netapi32 ws2_32) # WNet, NetShareEnum; getaddrinfo
else()
    target_sources(infinity_core PRIVATE core/shares/LinuxShares.cpp core/shares/Smb2Client.cpp)
    target_link_libraries(infinity_core PRIVATE infinity_smb2)
endif()
if(WIN32)
    target_sources(infinity_core PRIVATE core/system/HttpStream_win.cpp core/system/Process_win.cpp)
    target_link_libraries(infinity_core PRIVATE winhttp iphlpapi) # iphlpapi: the network the top bar shows
else()
    target_sources(infinity_core PRIVATE core/system/HttpStream_posix.cpp core/system/Process_posix.cpp core/platform/DesktopOpen_posix.cpp)
    target_link_libraries(infinity_core PRIVATE dl)
endif()
target_include_directories(infinity_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(infinity_core PUBLIC npln yyjson PRIVATE archive_static)
infinity_warnings(infinity_core)

# infinity_ui: the window, input, navigation and pages.
add_library(infinity_ui STATIC
    ui/host/SdlHost.cpp
    ui/host/SdlInput.cpp
    ui/host/InputNames.cpp
    ui/host/DesktopLinks.cpp
    ui/nav/PageRegistry.cpp
    ui/nav/PageStack.cpp
    ui/explorer/Explorer.cpp
    ui/explorer/MachineFiles.cpp
    ui/explorer/NetworkShares.cpp
    ui/explorer/ShareFormView.cpp
    ui/pages/AccountMenu.cpp
    ui/pages/AddGamePage.cpp
    ui/pages/LauncherSettingsPage.cpp
    ui/pages/PrivacyPage.cpp
    ui/pages/ChangelogPage.cpp
    ui/pages/FriendsPanel.cpp
    ui/pages/GalleryPage.cpp
    ui/pages/Cards.cpp
    ui/pages/GameCommunityView.cpp
    ui/pages/GamePage.cpp
    ui/pages/GameFoldersPage.cpp
    ui/pages/GameSettingsPage.cpp
    ui/pages/OnlineOptionsPage.cpp
    ui/pages/SettingRows.cpp
    ui/pages/BindingsView.cpp
    ui/media/AudioEndpoints.cpp
    ui/media/SdlMedia.cpp
    ui/pages/GetModsView.cpp
    ui/pages/HomePage.cpp
    ui/pages/LeaderboardView.cpp
    ui/pages/ModsView.cpp
    ui/pages/NewGameView.cpp
    ui/pages/PlayerGamePage.cpp
    ui/pages/ProfileGamesView.cpp
    ui/pages/ProfilePage.cpp
    ui/pages/SignInPage.cpp
    ui/pages/welcome/DiscordStep.cpp
    ui/pages/welcome/IntroStep.cpp
    ui/pages/welcome/LanguageStep.cpp
    ui/pages/welcome/LooksStep.cpp
    ui/pages/welcome/WelcomeFlow.cpp
    ui/pages/welcome/WelcomeStep.cpp
    ui/pages/Toolbar.cpp
    ui/pages/UninstallView.cpp)
target_include_directories(infinity_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(infinity_ui PUBLIC infinity_core infinity_kit SDL3::SDL3-static)
if(WIN32)
    target_link_libraries(infinity_ui PRIVATE ole32) # the audio endpoints' ids (MMDevice API)
endif()
infinity_warnings(infinity_ui)

# The parts of the app the tests reach (command line).
add_library(infinity_app_logic STATIC app/CommandLine.cpp app/EmbeddedData.cpp app/HomeLayout.cpp)
target_include_directories(infinity_app_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(infinity_app_logic PUBLIC infinity_core)
# #embed: a change to the data builds the file that embeds it again
file(GLOB_RECURSE INFINITY_EMBEDDED_DATA CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/data/i18n/* ${PROJECT_SOURCE_DIR}/data/brand/*)
list(APPEND INFINITY_EMBEDDED_DATA ${PROJECT_SOURCE_DIR}/CHANGELOG.md)
# The game library built in: every file of the games data/games/library.json lists, its #embed written here into
# generated/EmbeddedGames.inc (EmbeddedData.cpp includes it).
set(INFINITY_GAMES_DIR ${PROJECT_SOURCE_DIR}/data/games)
if(NOT EXISTS ${INFINITY_GAMES_DIR}/library.json)
    message(FATAL_ERROR "data/games is empty: git submodule update --init")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${INFINITY_GAMES_DIR}/library.json)
file(READ ${INFINITY_GAMES_DIR}/library.json library)
string(JSON revision GET "${library}" revision)
string(JSON games LENGTH "${library}" games)
math(EXPR games "${games} - 1")
set(INFINITY_GAME_ARRAYS "")
set(INFINITY_GAME_ENTRIES "")
set(index 0)
foreach(at RANGE ${games})
    string(JSON game GET "${library}" games ${at})
    file(GLOB files CONFIGURE_DEPENDS RELATIVE ${INFINITY_GAMES_DIR}/${game}
         ${INFINITY_GAMES_DIR}/${game}/*.json ${INFINITY_GAMES_DIR}/${game}/art/*.png ${INFINITY_GAMES_DIR}/${game}/i18n/*.lang)
    list(SORT files)
    foreach(file IN LISTS files)
        # as bytes, a 0 after them: PNGs hold values a char constant may not
        string(APPEND INFINITY_GAME_ARRAYS "constexpr unsigned char kGameFile${index}[] = {\n#embed \"${INFINITY_GAMES_DIR}/${game}/${file}\"\n    , 0};\n")
        string(APPEND INFINITY_GAME_ENTRIES "    {\"${game}\", \"${file}\", {reinterpret_cast<const char *>(kGameFile${index}), sizeof kGameFile${index} - 1}},\n")
        list(APPEND INFINITY_EMBEDDED_DATA ${INFINITY_GAMES_DIR}/${game}/${file})
        math(EXPR index "${index} + 1")
    endforeach()
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedGames.inc
     CONTENT "// Written by src/CMakeLists.txt from data/games: never edit.\nconstexpr int64_t kGameLibraryRevision = ${revision};\n@INFINITY_GAME_ARRAYS@const GameFileBytes kGameFiles[] = {\n@INFINITY_GAME_ENTRIES@};\n"
     @ONLY)
set_source_files_properties(app/EmbeddedData.cpp PROPERTIES OBJECT_DEPENDS "${INFINITY_EMBEDDED_DATA}")
target_include_directories(infinity_app_logic PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
infinity_warnings(infinity_app_logic)

add_executable(infinity-launcher WIN32
    app/Application.cpp
    app/EmbeddedArt.cpp
    app/RemotePictures.cpp
    app/Appearance.cpp
    app/InterfaceSize.cpp
    app/DeviceStatusPoller.cpp
    app/GameComposition.cpp
    app/Localization.cpp
    app/main.cpp)
target_compile_definitions(infinity-launcher PRIVATE INFINITY_VERSION="${PROJECT_VERSION}")
target_include_directories(infinity-launcher SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb) # stb_image: RemotePictures.cpp
target_link_libraries(infinity-launcher PRIVATE infinity_ui infinity_app_logic)
infinity_warnings(infinity-launcher)
infinity_static_runtime(infinity-launcher)
set_target_properties(infinity-launcher PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

# An icon inside a Windows program (Linux has none: the window gets a picture, SdlHost, and the AppImage its own).
function(infinity_icon target script icon)
    if(WIN32)
        target_sources(${target} PRIVATE ${script})
        set_source_files_properties(${script} PROPERTIES OBJECT_DEPENDS ${PROJECT_SOURCE_DIR}/data/brand/icons/${icon})
    endif()
endfunction()
infinity_icon(infinity-launcher app/infinity-launcher.rc launcher.ico)

# infinity-updater: installs a launcher update once the launcher ends (the stages in a window), then starts it again.
# It reads the launcher's settings for its language and look.
add_executable(infinity-updater WIN32
    updater/main.cpp
    updater/UpdaterView.cpp
    app/Appearance.cpp
    app/Localization.cpp)
target_link_libraries(infinity-updater PRIVATE infinity_ui infinity_app_logic)
infinity_warnings(infinity-updater)
infinity_static_runtime(infinity-updater)
set_target_properties(infinity-updater PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
infinity_icon(infinity-updater updater/infinity-updater.rc updater.ico)
