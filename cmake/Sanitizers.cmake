# enable_sanitizers(<target>)
# Adds AddressSanitizer (and UBSan on GCC/Clang) when
# <project>_ENABLE_ASAN is ON. Use it in Debug builds to catch memory bugs:
# use-after-free, double delete, out-of-bounds access, leaks (Linux).
function(enable_sanitizers target)
    if(NOT ${PROJECT_NAME}_ENABLE_ASAN)
        return()
    endif()

    if(MINGW)
        # MinGW GCC ships without the sanitizer runtimes, so -fsanitize fails to link.
        get_property(warned GLOBAL PROPERTY _asan_mingw_warned)
        if(NOT warned)
            message(WARNING "AddressSanitizer is not supported with MinGW GCC; "
                            "ignoring ${PROJECT_NAME}_ENABLE_ASAN. "
                            "Use the vs2022-asan preset (MSVC) or Linux/WSL instead.")
            set_property(GLOBAL PROPERTY _asan_mingw_warned TRUE)
        endif()
        return()
    endif()

    if(MSVC)
        target_compile_options(${target} PRIVATE /fsanitize=address /Zi)
        # ASan on MSVC does not work with incremental linking.
        target_link_options(${target} PRIVATE /INCREMENTAL:NO)
    else()
        target_compile_options(${target} PRIVATE
            -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
endfunction()
