# set_project_warnings(<target>)
# Turns on a strict but practical set of warnings for <target>.
function(set_project_warnings target)
    set(msvc_warnings
        /W4          # high warning level
        /permissive- # standard-conforming mode
        /w14242      # possible loss of data in conversion
        /w14254      # larger bit field assigned to smaller one
        /w14263      # member function hides base virtual function
        /w14265      # virtual functions but non-virtual destructor
        /w14287      # unsigned/negative constant mismatch
        /w14296      # expression is always true/false
        /w14311      # pointer truncation
        /w14545 /w14546 /w14547 /w14549 /w14555  # suspicious expressions
        /w14619      # unknown pragma warning number
        /w14640      # thread-unsafe static member init
        /w14826      # sign-extended conversion
        /w14905 /w14906  # string literal casts
        /w14928      # illegal copy-initialization
    )
    set(gcc_clang_warnings
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wnon-virtual-dtor
        -Wold-style-cast
        -Wcast-align
        -Wunused
        -Woverloaded-virtual
        -Wconversion
        -Wsign-conversion
        -Wnull-dereference
        -Wdouble-promotion
        -Wformat=2
        -Wimplicit-fallthrough
    )

    if(${PROJECT_NAME}_WARNINGS_AS_ERRORS)
        list(APPEND msvc_warnings /WX)
        list(APPEND gcc_clang_warnings -Werror)
    endif()

    if(MSVC)
        target_compile_options(${target} PRIVATE ${msvc_warnings})
    else()
        target_compile_options(${target} PRIVATE ${gcc_clang_warnings})
    endif()
endfunction()
