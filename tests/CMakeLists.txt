# CMP0175: add_custom_command(TARGET) rejects DEPENDS keyword (we removed it)
# and other invalid arguments. Set NEW to silence the author warning.
cmake_policy(SET CMP0175 NEW)

# Tracked C++ test tree (restored 2026-11-17). The root CMake only adds
# this directory when tests/CMakeLists.txt exists, which is why ctest
# previously found no tests in fresh checkouts.
find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
    message(WARNING "GTest not found - fo_tests will not be built. "
                    "Install gtest (vcpkg manifest provides it) or pass its prefix via CMAKE_PREFIX_PATH.")
    return()
endif()

add_executable(fo_tests
    test_audit_logger.cpp
    test_c_api.cpp
    test_database.cpp
    test_cli_integration.cpp
    test_file_repository.cpp
    test_operation_repository.cpp
    test_provider_registry.cpp
    test_scanners.cpp
    test_deep_walks.cpp
    test_thread_containment.cpp
    test_search_engine.cpp
    test_vault_manager.cpp
    # Recovered test tree (restored 2026-11-17..2026-12-08): files that
    # survived only in old commits until the recovery pass. Wired in bulk
    # 2026-12-09 so ctest actually exercises them; any file that fails to
    # compile is triaged out individually rather than silently dropped.
    test_archive.cpp
    test_autodev_comprehensive.cpp
    test_autonomous_protocol_e2e.cpp
    test_autonomous_sync.cpp
    test_batch_rename.cpp
    test_cloud_metadata_neural.cpp
    test_conversion_clip_dedup.cpp
    test_distributed_sync.cpp
    test_dupe_finder_imageviewer.cpp
    test_engine_integration.cpp
    test_enhanced_fileops.cpp
    test_export.cpp
    test_file_watcher.cpp
    test_hasher.cpp
    test_hex_editor.cpp
    test_ingestion_pipeline.cpp
    test_integration.cpp
    test_linter.cpp
    test_markdown_viewer.cpp
    test_nexus_cleanup.cpp
    test_omni_remote.cpp
    test_omniclerk_watcher.cpp
    test_omniflow.cpp
    test_omniflow_extra.cpp
    test_performance_monitor.cpp
    test_pii_virtualfs_time.cpp
    test_repositories.cpp
    test_rule_engine.cpp
    test_scanner.cpp
    test_session_healing_hierarchy.cpp
    test_shadow_sorter_copy.cpp
    test_thumbnail_ads.cpp
    test_treemap_pruner.cpp
)
target_link_libraries(fo_tests PRIVATE fo_core GTest::gtest_main)
if(TARGET fo_c_api)
    target_link_libraries(fo_tests PRIVATE fo_c_api)

    # Pure-C consumer smoke test: proves the public header is
    # C-compilable and the ABI works from a C TU (scan, lint,
    # history, ignore, search, undo, organize dry-run, count).
    # Lost in a June-2026 merge-conflict resolution that
    # deleted this file and its wiring; restored 2026-11-27.
    # test_autonomous_dev_protocol.cpp looks like it carries its own main()
    # but that match is inside a string literal (it writes a stub main.cpp to
    # disk as test data), so it links gtest_main like every other test TU.
    add_executable(fo_autonomous_dev_protocol_test test_autonomous_dev_protocol.cpp)
    target_link_libraries(fo_autonomous_dev_protocol_test PRIVATE fo_core GTest::gtest_main)
    if(TARGET fo_c_api)
        target_link_libraries(fo_autonomous_dev_protocol_test PRIVATE fo_c_api)
    endif()
    add_test(NAME fo_autonomous_dev_protocol_test COMMAND fo_autonomous_dev_protocol_test)

    add_executable(fo_c_api_smoke c_api_smoke.c)
    target_link_libraries(fo_c_api_smoke PRIVATE fo_c_api)
    set_target_properties(fo_c_api_smoke PROPERTIES LINKER_LANGUAGE CXX)
    add_test(NAME fo_c_api_smoke COMMAND fo_c_api_smoke)
endif()

# fo_core links many shared provider libraries; gtest discovery executes
# fo_tests at build time, so the runtime DLLs must sit beside it first.
add_custom_command(TARGET fo_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:fo_tests> $<TARGET_FILE_DIR:fo_tests>
    COMMAND_EXPAND_LISTS)

# TARGET_RUNTIME_DLLS only covers imported targets; providers linked by
# plain library names (OpenCV's ${OpenCV_LIBS}, lean-prefix staged libs)
# contribute no DLL paths, and gtest discovery then fails with 0xc0000135
# in trees that lack them (observed in build-msvc). Copying whole prefix
# bin dirs instead shadowed good DLLs with debug variants (0xc0000005),
# so resolve the exact set the loader needs from the linked executable.
set(_fo_test_search_dirs "")
foreach(_prefix IN LISTS CMAKE_PREFIX_PATH)
    if(EXISTS "${_prefix}/bin")
        list(APPEND _fo_test_search_dirs "${_prefix}/bin")
    endif()
endforeach()
if(OpenCV_DIR AND EXISTS "${OpenCV_DIR}/../bin")
    list(APPEND _fo_test_search_dirs "${OpenCV_DIR}/../bin")
endif()
add_custom_command(TARGET fo_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND}
            "-DFO_TEST_EXE=$<TARGET_FILE:fo_tests>"
            "-DFO_TEST_DEST=$<TARGET_FILE_DIR:fo_tests>"
            "-DFO_TEST_SEARCH_DIRS=${_fo_test_search_dirs}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/copy_runtime_deps.cmake)

include(GoogleTest)
# A hung test must fail, not stall the suite forever: two
# RegistryFixture flow tests were observed blocked at ~0 CPU for
# 20+ minutes under heavy parallel machine load (standalone they
# pass in ~15 ms; not reproducible in isolation). 120s is far
# above the slowest legitimate test (520-file batch undo).
gtest_discover_tests(fo_tests PROPERTIES TIMEOUT 120)
