# Copy the exact runtime DLLs FO_TEST_EXE needs beside it, so gtest
# discovery can execute it at build time. Resolving from the linked
# executable (instead of globbing prefix bin dirs) avoids shadowing a
# good DLL with a same-named debug/other-build variant.
# -D inputs: FO_TEST_EXE, FO_TEST_DEST, FO_TEST_SEARCH_DIRS (; list).

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${FO_TEST_EXE}"
    RESOLVED_DEPENDENCIES_VAR _resolved
    UNRESOLVED_DEPENDENCIES_VAR _unresolved
    CONFLICTING_DEPENDENCIES_PREFIX _conflicting
    DIRECTORIES ${FO_TEST_SEARCH_DIRS}
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-")

foreach(_dep IN LISTS _resolved)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${_dep}" "${FO_TEST_DEST}")
endforeach()

if(_unresolved)
    # Name the real target and the consequence: this warning once
    # scrolled past in a build log while fo_benchmarks.exe silently
    # shipped without its FFmpeg DLLs and failed to load at runtime
    # (exit 127, zero benchmarks "registered") — the message used to
    # say "fo_tests" for every target, which hid the connection.
    get_filename_component(_exe_name "${FO_TEST_EXE}" NAME)
    message(WARNING
        "${_exe_name} unresolved runtime dependencies: ${_unresolved} — "
        "these will NOT be copied next to it; the binary will fail to "
        "load at runtime (exit 127) until they exist in a search dir "
        "(${FO_TEST_SEARCH_DIRS}) or beside the exe.")
endif()
