add_executable(infinity_tests
    main.cpp
    OurGames.cpp
    core/BackgroundTest.cpp
    core/FriendsTest.cpp
    core/LauncherAccountsTest.cpp
    core/LobbyAlertsTest.cpp
    core/AppExtrasTest.cpp
    core/ApprovedModsTest.cpp
    core/LiveLibraryTest.cpp
    core/GameCatalogTest.cpp
    core/GamePacksTest.cpp
    core/OwnGamesTest.cpp
    core/GameSettingsTest.cpp
    core/KeyBindingsTest.cpp
    core/IniFileTest.cpp
    core/ModsTest.cpp
    core/NewGamesTest.cpp
    core/InstallTest.cpp
    core/RunnersTest.cpp
    core/SteamLinuxTest.cpp
    core/NspExtractorTest.cpp
    core/NupTest.cpp
    core/SetupJobTest.cpp
    core/SetupPlannerTest.cpp
    core/SetupProtocolsTest.cpp
    core/SettingsTest.cpp
    core/OnlineStatusTest.cpp
    core/OnlineOptionsTest.cpp
    core/PlayerProfilesTest.cpp
    core/UpdateTest.cpp
    core/CandidateTest.cpp
    core/ReleasePagesTest.cpp
    core/FileDriveTest.cpp
    core/UpdaterTest.cpp
    core/DataLocationTest.cpp
    core/PlayPreparationTest.cpp
    core/LaunchAdapterTest.cpp
    core/OpenSmashTest.cpp
    core/OtherServersTest.cpp
    core/ConnectTaskTest.cpp
    core/PlayPlacesTest.cpp
    core/SignInServiceTest.cpp
    core/SystemTest.cpp
    core/ArchiveTest.cpp
    core/TextCatalogTest.cpp
    app/ArtDownloadsTest.cpp
    ${PROJECT_SOURCE_DIR}/src/app/ArtDownloads.cpp # the launcher's own
    ${PROJECT_SOURCE_DIR}/src/app/RemotePictures.cpp
    app/CommandLineTest.cpp
    app/HomeLayoutTest.cpp
    core/I18nTest.cpp
    core/GameTextsTest.cpp
    ui/ExplorerTest.cpp
    core/SharesTest.cpp
    ui/IconsTest.cpp
    ui/WelcomeFlowTest.cpp
    core/RecompUpdateTest.cpp
    core/RecompLauncherAdoptTest.cpp
    core/UninstallTest.cpp
    core/FileTreeTest.cpp
    core/DataFolderTest.cpp
    core/SetupInputsTest.cpp
    core/TrackRecordsTest.cpp
    core/RoomCommunityTest.cpp
    core/GameRecordsTest.cpp
    core/HttpStreamTest.cpp
    ui/PageStackTest.cpp
    ui/FontMemoryTest.cpp
    ui/FramePaceTest.cpp
    ui/RollTest.cpp
    ui/StripTest.cpp
    ui/ChangelogTest.cpp)
target_compile_definitions(infinity_tests PRIVATE INFINITY_VERSION="${INFINITY_FULL_VERSION}" INFINITY_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
# InfinityMP's own games, for the tests (the launcher has none built in: its games are the apps Infinity lists): every file of
# the games data/games/library.json lists, its #embed written here into generated/EmbeddedGames.inc (OurGames.cpp includes it).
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
set(INFINITY_GAME_DATA "")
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
        list(APPEND INFINITY_GAME_DATA ${INFINITY_GAMES_DIR}/${game}/${file})
        math(EXPR index "${index} + 1")
    endforeach()
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedGames.inc
     CONTENT "// Written by tests/CMakeLists.txt from data/games: never edit.\nconstexpr int64_t kGameLibraryRevision = ${revision};\n@INFINITY_GAME_ARRAYS@const GameFileBytes kGameFiles[] = {\n@INFINITY_GAME_ENTRIES@};\n"
     @ONLY)
# (clang 20.1.2, Ubuntu's, reads #embed's bytes as signed and calls each one over 127 narrowing; the byte is the same)
set_source_files_properties(OurGames.cpp PROPERTIES OBJECT_DEPENDS "${INFINITY_GAME_DATA}" COMPILE_OPTIONS -Wno-c++11-narrowing)
target_include_directories(infinity_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_include_directories(infinity_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb) # stb_image: RemotePictures.cpp
target_link_libraries(infinity_tests PRIVATE infinity_core infinity_ui infinity_app_logic doctest::doctest miniz_amalgamated)
if(WIN32)
  target_link_libraries(infinity_tests PRIVATE ws2_32)
endif()
infinity_warnings(infinity_tests)
infinity_static_runtime(infinity_tests)
add_test(NAME infinity_tests COMMAND infinity_tests)
