# Third-party dependencies fetched at configure time. Every download is pinned to a release and its SHA-256: a changed
# or replaced archive stops the build instead of being compiled.
include(FetchContent)

set(FETCHCONTENT_QUIET ON)

# SDL3: window, renderer, gamepads, touch, IME. Built static so the launcher ships as one executable.
set(INFINITY_SDL_VERSION "3.4.18")
FetchContent_Declare(SDL3
    URL "https://github.com/libsdl-org/SDL/releases/download/release-${INFINITY_SDL_VERSION}/SDL3-${INFINITY_SDL_VERSION}.tar.gz"
    URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SYSTEM)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(SDL3)

if(INFINITY_BUILD_TESTS)
    FetchContent_Declare(doctest
        URL "https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz"
        URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
        DOWNLOAD_EXTRACT_TIMESTAMP ON
        SYSTEM)
    set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(doctest)
endif()

# yyjson: the games' data files (data/games/*/game.json) and the Identity Provider's answers.
FetchContent_Declare(yyjson
    URL "https://github.com/ibireme/yyjson/archive/refs/tags/0.12.0.tar.gz"
    URL_HASH SHA256=b16246f617b2a136c78d73e5e2647c6f1de1313e46678062985bdcf1f40bb75d
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SYSTEM)
set(YYJSON_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YYJSON_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(yyjson)

# miniz: unpacking the recomps' release zips (and the gzip inside a .tar.gz).
FetchContent_Declare(miniz
    URL "https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip"
    URL_HASH SHA256=ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
FetchContent_MakeAvailable(miniz)
add_library(miniz_amalgamated STATIC ${miniz_SOURCE_DIR}/miniz.c)
target_include_directories(miniz_amalgamated SYSTEM PUBLIC ${miniz_SOURCE_DIR})
set_target_properties(miniz_amalgamated PROPERTIES C_STANDARD 11)
