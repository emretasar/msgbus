# Checks the layering rule from design.md §3.2: a layer may only include
# headers from itself and from the layers below it.
#
#   common  <-  protocol  <-  net  <-  broker
#                                  <-  client
#
# Run as a script (the "layering" test does this):
#   cmake -DROOT=<project folder> -P cmake/CheckLayering.cmake
# It scans include/msgbus/<layer>/ and src/<layer>/ for lines like
#   #include "msgbus/<other layer>/..."
# and fails with file:line for every include that breaks the rule.

cmake_minimum_required(VERSION 3.25) # for if(IN_LIST) and the policies of this project

if(NOT ROOT)
    message(FATAL_ERROR "Pass the project folder: -DROOT=<path>")
endif()

# For each layer: the layers it may include (itself included).
set(allowed_common   common)
set(allowed_protocol common protocol)
set(allowed_net      common protocol net)
set(allowed_broker   common protocol net broker)
set(allowed_client   common protocol net client)
set(layers common protocol net broker client)

set(violations 0)
foreach(layer IN LISTS layers)
    file(GLOB_RECURSE files
        "${ROOT}/include/msgbus/${layer}/*.hpp"
        "${ROOT}/src/${layer}/*.hpp"
        "${ROOT}/src/${layer}/*.cpp")
    foreach(file IN LISTS files)
        # Split the file into lines. ';', '[', ']' and '\' are replaced first,
        # because CMake lists treat them specially; an #include line never needs them.
        file(READ "${file}" content)
        string(REGEX REPLACE "[][;\\]" "_" content "${content}")
        string(REPLACE "\n" ";" lines "${content}")
        set(line_no 0)
        foreach(line IN LISTS lines)
            math(EXPR line_no "${line_no} + 1")
            if(line MATCHES "^[ \t]*#[ \t]*include[ \t]*[\"<]msgbus/([A-Za-z0-9_]+)/")
                set(target "${CMAKE_MATCH_1}")
                if(NOT target IN_LIST allowed_${layer})
                    file(RELATIVE_PATH rel "${ROOT}" "${file}")
                    list(JOIN allowed_${layer} ", " allowed_text)
                    message(SEND_ERROR "${rel}:${line_no}: layer '${layer}' must not include "
                               "'msgbus/${target}/' (allowed: ${allowed_text})")
                    math(EXPR violations "${violations} + 1")
                endif()
            endif()
        endforeach()
    endforeach()
endforeach()

if(violations GREATER 0)
    message(FATAL_ERROR "${violations} layering violation(s) found")
endif()
message(STATUS "Layering OK")
