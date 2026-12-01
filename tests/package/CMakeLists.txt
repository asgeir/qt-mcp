# An application that uses an installed QtMcp through find_package (design 0025).
# Built and checked by tests/package_test.py; not part of QtMcp's own build.
cmake_minimum_required(VERSION 3.24)
project(QtMcpPackageTest LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
find_package(QtMcp ${QTMCP_EXPECTED_VERSION} REQUIRED COMPONENTS Widgets Quick)
qt_standard_project_setup()

if(NOT TARGET QtMcp::qtmcp-bridge)
    message(FATAL_ERROR "the QtMcp package has no QtMcp::qtmcp-bridge")
endif()

qt_add_executable(package-consumer main.cpp)
target_link_libraries(package-consumer PRIVATE Qt6::Widgets QtMcp::Widgets QtMcp::Quick)
set_target_properties(package-consumer PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
