# The npln mod core's portable C (github.com/anarqz/mkwmp, npln/mod-core/src at f743dc2, GPL-3.0, same author): the
# Identity Provider's API (seatapi), HTTP, secrets, files, threads and the shared Infinity account store
# (%APPDATA%\Infinity\accounts.dat, ~/.config/infinity/accounts.dat) that every Infinity mod reads, and the check of an
# Ed25519 signature (updater/upd_crypto).
# Unchanged: the product names are given here, as a mod gives them.
add_library(npln STATIC
    seatapi.c
    online/store.c
    updater/upd_crypto.c
    third_party/qrcodegen.c)
if(WIN32)
    target_sources(npln PRIVATE plat_win.c plat_http_win.c plat_secret_win.c plat_files_win.c)
    target_link_libraries(npln PUBLIC winhttp crypt32 ws2_32 bcrypt)
else()
    target_sources(npln PRIVATE plat_posix.c plat_http_posix.c plat_secret_posix.c plat_files_posix.c)
    target_link_libraries(npln PUBLIC ${CMAKE_DL_LIBS} pthread)
endif()
target_include_directories(npln SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(npln PUBLIC
    NPLN_PRODUCT_ID="infinity-launcher"
    NPLN_PRODUCT_GAME="infinity-launcher"
    NPLN_PRODUCT_NAME="Infinity Launcher"
    NPLN_PRODUCT_REPO="InfinityMP/Launcher"
    NPLN_PRODUCT_ENV="INFINITY")
set_target_properties(npln PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)
