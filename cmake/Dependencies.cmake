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

# libarchive: reads the archives mods and games come in (ZIP, RAR 4 and 5, 7z) inside the launcher, the same on
# Windows and Linux: no unrar, 7z or bsdtar is needed on the machine. Built static with only what reading needs:
# zlib (Deflate) and liblzma (LZMA, LZMA2, XZ) built here too; RAR's own codecs, PPMd and BCJ2 are libarchive's own.
# No crypto, iconv, ACL, xattr or XML: nothing beyond libc is linked (Windows' bcrypt.dll aside).

# zlib: only its compression sources, compiled here (its CMake renames zconf.h and builds a shared library too).
FetchContent_Declare(zlib
    URL "https://github.com/madler/zlib/releases/download/v1.4/zlib-1.4.tar.gz"
    URL_HASH SHA256=02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SOURCE_SUBDIR no-cmake)
FetchContent_MakeAvailable(zlib)
add_library(infinity_zlib STATIC
    ${zlib_SOURCE_DIR}/adler32.c ${zlib_SOURCE_DIR}/compress.c ${zlib_SOURCE_DIR}/crc32.c ${zlib_SOURCE_DIR}/deflate.c
    ${zlib_SOURCE_DIR}/infback.c ${zlib_SOURCE_DIR}/inffast.c ${zlib_SOURCE_DIR}/inflate.c ${zlib_SOURCE_DIR}/inftrees.c
    ${zlib_SOURCE_DIR}/trees.c ${zlib_SOURCE_DIR}/uncompr.c ${zlib_SOURCE_DIR}/zutil.c)
target_include_directories(infinity_zlib SYSTEM PUBLIC ${zlib_SOURCE_DIR})
set_target_properties(infinity_zlib PROPERTIES C_STANDARD 11 POSITION_INDEPENDENT_CODE ON)

# liblzma, from xz: the library alone, single-threaded (a reader's decoding needs no threads).
FetchContent_Declare(xz
    URL "https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz"
    URL_HASH SHA256=7393bd41ebac79c9817547f27b599a55db5574978f5902453f5a9e6665fec789
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SYSTEM)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(XZ_THREADS no CACHE STRING "" FORCE)
set(XZ_NLS OFF CACHE BOOL "" FORCE)
set(XZ_DOC OFF CACHE BOOL "" FORCE)
set(XZ_DOXYGEN OFF CACHE BOOL "" FORCE)
set(XZ_LZIP_DECODER OFF CACHE BOOL "" FORCE)
set(XZ_MICROLZMA_ENCODER OFF CACHE BOOL "" FORCE)
set(XZ_MICROLZMA_DECODER OFF CACHE BOOL "" FORCE)
foreach(tool XZ_TOOL_XZ XZ_TOOL_XZDEC XZ_TOOL_LZMADEC XZ_TOOL_LZMAINFO XZ_TOOL_SCRIPTS XZ_TOOL_SYMLINKS XZ_TOOL_SYMLINKS_LZMA)
    set(${tool} OFF CACHE BOOL "" FORCE)
endforeach()
FetchContent_MakeAvailable(xz)
set_target_properties(liblzma PROPERTIES POSITION_INDEPENDENT_CODE ON)

# libarchive finds zlib and liblzma with find_package: answered from the redirect folder find_package reads first,
# with the two libraries just made (its checks that try to link them fail quietly and change nothing that reading uses).
file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/zlib-config.cmake"
    "set(ZLIB_INCLUDE_DIR \"${zlib_SOURCE_DIR}\")\nset(ZLIB_INCLUDE_DIRS \"${zlib_SOURCE_DIR}\")\n"
    "set(ZLIB_LIBRARY infinity_zlib)\nset(ZLIB_LIBRARIES infinity_zlib)\nset(ZLIB_VERSION_STRING 1.4)\nset(ZLIB_VERSION 1.4)\n")
file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/zlib-config-version.cmake"
    "set(PACKAGE_VERSION 1.4)\nset(PACKAGE_VERSION_COMPATIBLE TRUE)\n")
file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/liblzma-config.cmake"
    "set(LIBLZMA_FOUND TRUE)\nset(LIBLZMA_INCLUDE_DIR \"${xz_SOURCE_DIR}/src/liblzma/api\")\n"
    "set(LIBLZMA_INCLUDE_DIRS \"${xz_SOURCE_DIR}/src/liblzma/api\")\nset(LIBLZMA_LIBRARY liblzma)\nset(LIBLZMA_LIBRARIES liblzma)\n")
FetchContent_Declare(libarchive
    URL "https://github.com/libarchive/libarchive/releases/download/v3.8.11/libarchive-3.8.11.tar.gz"
    URL_HASH SHA256=900fe9fc7237c2b04f090f3c3648de8fe597525771f5035016537ce2d667d12b
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SYSTEM)
foreach(off ENABLE_WERROR ENABLE_MBEDTLS ENABLE_NETTLE ENABLE_OPENSSL ENABLE_MD ENABLE_LIBB2 ENABLE_LZ4 ENABLE_LZO
        ENABLE_ZSTD ENABLE_BZip2 ENABLE_LIBXML2 ENABLE_BSDXML ENABLE_EXPAT ENABLE_WIN32_XMLLITE ENABLE_PCREPOSIX
        ENABLE_PCRE2POSIX ENABLE_LIBGCC ENABLE_CNG ENABLE_TAR ENABLE_CPIO ENABLE_CAT ENABLE_UNZIP ENABLE_XATTR ENABLE_ACL
        ENABLE_ICONV ENABLE_TEST ENABLE_COVERAGE ENABLE_INSTALL)
    set(${off} OFF CACHE BOOL "" FORCE)
endforeach()
set(POSIX_REGEX_LIB NONE CACHE STRING "" FORCE) # regular expressions serve bsdtar's options only
set(ENABLE_ZLIB ON CACHE BOOL "" FORCE)
set(ENABLE_LZMA ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(libarchive)
target_compile_definitions(archive_static PUBLIC LIBARCHIVE_STATIC)
set_target_properties(archive_static PROPERTIES POSITION_INDEPENDENT_CODE ON)

# miniz: the tests write their zips with it.
FetchContent_Declare(miniz
    URL "https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip"
    URL_HASH SHA256=ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
FetchContent_MakeAvailable(miniz)
add_library(miniz_amalgamated STATIC ${miniz_SOURCE_DIR}/miniz.c)
target_include_directories(miniz_amalgamated SYSTEM PUBLIC ${miniz_SOURCE_DIR})
set_target_properties(miniz_amalgamated PROPERTIES C_STANDARD 11)

# libsmb2: the built-in userspace SMB2/3 client a network share is read with on Linux when the system has no way to
# mount it (SteamOS without GVfs, no root for mount.cifs). LGPL-2.1, linked in statically: no kerberos, no examples,
# no tests; its sources compiled here with a config.h of their own (its CMake looks for krb5 and builds a shared library).
if(NOT WIN32)
    FetchContent_Declare(libsmb2
        URL "https://github.com/sahlberg/libsmb2/archive/refs/tags/libsmb2-6.3.2.tar.gz"
        URL_HASH SHA256=a9e59c2e0bf5fe1232142e2ae3a00697046a0201ce85ae5f80af714cc85dc66a
        DOWNLOAD_EXTRACT_TIMESTAMP ON
        SOURCE_SUBDIR no-cmake)
    FetchContent_MakeAvailable(libsmb2)
    set(INFINITY_SMB2_SOURCES aes.c aes128ccm.c alloc.c asn1-ber.c compat.c dcerpc.c dcerpc-lsa.c dcerpc-srvsvc.c errors.c
        hmac.c hmac-md5.c init.c libsmb2.c md4c.c md5.c ntlmssp.c pdu.c sha1.c sha224-256.c sha384-512.c smb2-cmd-close.c
        smb2-cmd-create.c smb2-cmd-echo.c smb2-cmd-error.c smb2-cmd-flush.c smb2-cmd-ioctl.c smb2-cmd-lock.c
        smb2-cmd-logoff.c smb2-cmd-negotiate.c smb2-cmd-notify-change.c smb2-cmd-oplock-break.c smb2-cmd-query-directory.c
        smb2-cmd-query-info.c smb2-cmd-read.c smb2-cmd-session-setup.c smb2-cmd-set-info.c smb2-cmd-tree-connect.c
        smb2-cmd-tree-disconnect.c smb2-cmd-write.c smb2-data-file-info.c smb2-data-filesystem-info.c
        smb2-data-security-descriptor.c smb2-data-reparse-point.c smb2-share-enum.c smb3-seal.c smb2-signing.c socket.c
        spnego-wrapper.c sync.c timestamps.c unicode.c usha.c)
    list(TRANSFORM INFINITY_SMB2_SOURCES PREPEND ${libsmb2_SOURCE_DIR}/lib/)
    set(INFINITY_SMB2_CONFIG "")
    foreach(have ARPA_INET_H DLFCN_H FCNTL_H INTTYPES_H NETDB_H NETINET_IN_H NETINET_TCP_H POLL_H SOCKADDR_STORAGE LINGER
            STDINT_H STDIO_H STDLIB_H STRINGS_H STRING_H SYS_IOCTL_H SYS_POLL_H SYS_SOCKET_H SYS_STAT_H SYS_TYPES_H SYS_UIO_H
            TIME_H SYS_TIME_H UNISTD_H ERRNO_H SYS_ERRNO_H)
        string(APPEND INFINITY_SMB2_CONFIG "#define HAVE_${have} 1\n")
    endforeach()
    file(WRITE ${CMAKE_BINARY_DIR}/libsmb2-config/config.h
        "/* libsmb2's config.h for Linux (glibc), written by cmake/Dependencies.cmake */\n${INFINITY_SMB2_CONFIG}#define STDC_HEADERS 1\n#define VERSION \"6.3.2\"\n")
    add_library(infinity_smb2 STATIC ${INFINITY_SMB2_SOURCES})
    target_include_directories(infinity_smb2 SYSTEM PUBLIC ${libsmb2_SOURCE_DIR}/include)
    target_include_directories(infinity_smb2 PRIVATE ${CMAKE_BINARY_DIR}/libsmb2-config ${libsmb2_SOURCE_DIR}/include/smb2 ${libsmb2_SOURCE_DIR}/lib)
    target_compile_definitions(infinity_smb2 PRIVATE HAVE_CONFIG_H _FILE_OFFSET_BITS=64 "_U_=__attribute__((unused))")
    target_compile_options(infinity_smb2 PRIVATE -w)
    set_target_properties(infinity_smb2 PROPERTIES C_STANDARD 11 C_EXTENSIONS ON POSITION_INDEPENDENT_CODE ON)
endif()