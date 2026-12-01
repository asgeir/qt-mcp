cmake_minimum_required(VERSION 3.24)

project(QtMcp
    VERSION 0.4.1
    DESCRIPTION "Embeddable Model Context Protocol server for Qt applications"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(QTMCP_BUILD_GUI      "Build the QtMcp::Gui window/input/screenshot tools" ON)
option(QTMCP_BUILD_WIDGETS  "Build the QtMcp::Widgets integration (if Qt6::Widgets is available)" ON)
option(QTMCP_BUILD_QUICK    "Build the QtMcp::Quick integration (if Qt6::Quick is available)" ON)
option(QTMCP_BUILD_BRIDGE   "Build qtmcp-bridge (stdio <-> QLocalSocket)" ON)
option(QTMCP_BUILD_EXAMPLES "Build the example applications" ${PROJECT_IS_TOP_LEVEL})
option(QTMCP_BUILD_TESTS    "Build the GoogleTest unit tests" ${PROJECT_IS_TOP_LEVEL})
option(QTMCP_COVERAGE       "Instrument for source-based code coverage (Clang) and add a 'coverage' target" OFF)
option(QTMCP_BUILD_FUZZERS  "Build libFuzzer targets (Clang with libFuzzer; see tests/fuzz)" OFF)
option(QTMCP_STRICT_WARNINGS "Build QtMcp's own targets with strict warnings, as errors" ${PROJECT_IS_TOP_LEVEL})
option(QTMCP_INSTALL        "Add install rules and the CMake package (off when QtMcp is part of another build)" ${PROJECT_IS_TOP_LEVEL})

# Static by default so the server can be dropped into an application without
# shipping extra libraries; set BUILD_SHARED_LIBS=ON for shared libraries.
if(BUILD_SHARED_LIBS)
    set(QTMCP_LIBRARY_TYPE SHARED)
else()
    set(QTMCP_LIBRARY_TYPE STATIC)
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network)
qt_standard_project_setup()

include(GenerateExportHeader)
include(GNUInstallDirs)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(QtMcpTooling)
include(QtMcpWarnings)

add_subdirectory(src/core)

if(QTMCP_BUILD_GUI)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Gui)
    add_subdirectory(src/gui)

    if(QTMCP_BUILD_WIDGETS)
        find_package(Qt6 6.8 QUIET COMPONENTS Widgets)
        if(Qt6Widgets_FOUND)
            add_subdirectory(src/widgets)
        endif()
    endif()

    if(QTMCP_BUILD_QUICK)
        find_package(Qt6 6.8 QUIET COMPONENTS Quick)
        if(Qt6Quick_FOUND)
            add_subdirectory(src/quick)
        endif()
    endif()
endif()

if(QTMCP_BUILD_BRIDGE)
    add_subdirectory(tools/bridge)
endif()

if(QTMCP_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

if(QTMCP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(QTMCP_BUILD_FUZZERS)
    add_subdirectory(tests/fuzz)
endif()

qtmcp_add_tooling_targets()
qtmcp_apply_warnings()

include(QtMcpInstall)
qtmcp_set_library_properties()
if(QTMCP_INSTALL)
    qtmcp_install()
endif()
