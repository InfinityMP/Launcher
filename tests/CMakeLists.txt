add_executable(infinity_tests
    main.cpp
    core/FriendsTest.cpp
    core/GameCatalogTest.cpp
    core/GameSettingsTest.cpp
    core/IniFileTest.cpp
    core/InstallTest.cpp
    core/RunnersTest.cpp
    core/SetupJobTest.cpp
    core/SetupPlannerTest.cpp
    core/SetupProtocolsTest.cpp
    core/SettingsTest.cpp
    core/OnlineStatusTest.cpp
    core/UpdateTest.cpp
    core/PlayPreparationTest.cpp
    core/SignInServiceTest.cpp
    core/SystemTest.cpp
    core/TextCatalogTest.cpp
    app/CommandLineTest.cpp
    core/I18nTest.cpp
    ui/ExplorerTest.cpp
    ui/IconsTest.cpp
    core/RecompUpdateTest.cpp
    ui/PageStackTest.cpp)
target_link_libraries(infinity_tests PRIVATE infinity_core infinity_ui infinity_app_logic doctest::doctest miniz_amalgamated)
infinity_warnings(infinity_tests)
infinity_static_runtime(infinity_tests)
add_test(NAME infinity_tests COMMAND infinity_tests)
