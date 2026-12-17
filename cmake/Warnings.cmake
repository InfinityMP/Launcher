# Warnings for our own code. Vendored and fetched code is compiled without them.
function(infinity_warnings target)
    target_compile_options(${target} PRIVATE
        -Wall -Wextra -Wpedantic
        -Wshadow -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual
        -Wconversion -Wsign-conversion -Wnull-dereference -Wimplicit-fallthrough
        -Wno-c23-extensions)
endfunction()

# Executables carry their C and C++ runtimes inside on Windows: nothing to install beside them.
function(infinity_static_runtime target)
    if(WIN32)
        target_link_options(${target} PRIVATE -static)
    endif()
endfunction()
