cmake_minimum_required(VERSION 3.16)
# CMP0175: add_custom_command(TARGET) rejects DEPENDS and other invalid args
cmake_policy(SET CMP0175 NEW)

project(bobfilezEngine LANGUAGES C CXX)

enable_testing()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

if(DEFINED ENV{VCPKG_ROOT} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
        CACHE STRING "Vcpkg toolchain file")
endif()

option(FO_BUILD_CLI "Build the CLI engine" ON)
option(FO_BUILD_GUI "Build the BobUI-backed GUI" OFF)
option(FO_BUILD_OMNI "Build the BobUI / Omni shell" ON)
# GUI lane decision (2026-12-01 three-model consensus): web-first permanently.
# BobUI/JUCE/BTK/BobGUI demo lanes are archived in archive/gui-lanes-2026-12-01/.
# Qt6 is the frozen designated successor ON PAPER — not an active lane.
# No new native GUI frameworks; do not relitigate this decision.
option(FO_BUILD_QT_DEMO "Build the plain Qt demo frontend (FROZEN successor lane — paper only, do not extend)" OFF)
option(FO_BUILD_BENCH "Build benchmark tools" ON)
option(FO_BUILD_TESTS "Build unit tests" ON)
option(FO_BUILD_FUZZERS "Build libFuzzer targets" OFF)

# Read version from VERSION.md
file(READ "${CMAKE_SOURCE_DIR}/VERSION.md" FO_VERSION_STRING)
string(STRIP "${FO_VERSION_STRING}" FO_VERSION_STRING)

if(FO_BUILD_GUI OR FO_BUILD_OMNI)
  include(BobUIQtSetup)
  fo_configure_bobui_qt()
endif()

add_subdirectory(core)
if(FO_BUILD_CLI)
  add_subdirectory(cli)
endif()
if(FO_BUILD_GUI)
  add_subdirectory(gui)
endif()
if(FO_BUILD_OMNI)
  add_subdirectory(gui/omni)
endif()
if(FO_BUILD_QT_DEMO)
  add_subdirectory(frontends/qt)
endif()
if(FO_BUILD_BENCH)
  add_subdirectory(benchmarks)
endif()
if(FO_BUILD_TESTS AND EXISTS "${CMAKE_SOURCE_DIR}/tests/CMakeLists.txt")
  add_subdirectory(tests)
endif()

if(FO_BUILD_FUZZERS)
  add_subdirectory(fuzz)
endif()

# --- CPack Configuration ---
if(FO_BUILD_CLI)
    # Set package information
    set(CPACK_PACKAGE_NAME "bobfilez")
    set(CPACK_PACKAGE_VENDOR "bobfilez Team")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "High-performance file organization tool")
    set(CPACK_PACKAGE_VERSION "${FO_VERSION_STRING}")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "bobfilez")
    set(CPACK_PACKAGE_CONTACT "maintainer@example.com")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE.txt")
    set(CPACK_RESOURCE_FILE_README "${CMAKE_SOURCE_DIR}/README.md")

    # Install main executable and docs
    install(TARGETS fo_cli DESTINATION bin)
    install(FILES "${CMAKE_SOURCE_DIR}/README.md" "${CMAKE_SOURCE_DIR}/LICENSE.txt" DESTINATION .)
    install(DIRECTORY "${CMAKE_SOURCE_DIR}/docs/" DESTINATION docs)

    # MSI (WIX) specific settings
    set(CPACK_GENERATOR "WIX;ZIP")
    set(CPACK_WIX_UPGRADE_GUID "53483952-4950-454C-454F-5247414E495A") # Fixed GUID for upgrades
    # set(CPACK_WIX_PRODUCT_ICON "${CMAKE_SOURCE_DIR}/docs/images/logo.ico") # Placeholder if needed
    # set(CPACK_WIX_UI_BANNER "${CMAKE_SOURCE_DIR}/docs/images/banner.bmp") # Placeholder
    # set(CPACK_WIX_UI_DIALOG "${CMAKE_SOURCE_DIR}/docs/images/dialog.bmp") # Placeholder

    # Allow CMake to find WiX if installed via standard paths
    # Note: User must have WiX Toolset installed.

    include(CPack)
endif()
