# Chores: a to-do list that keeps its chores in a JSON file.
#
# Builds inside Sonde's tree (examples/CMakeLists.txt), or on its own against an
# installed Sonde:
#
#   cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/path/to/sonde-install
#   cmake --build build && ctest --test-dir build
cmake_minimum_required(VERSION 3.24)
project(Chores LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    # No version: this example goes with the Sonde it ships in, and before 1.0 a
    # version here would refuse the next minor release.
    find_package(Sonde REQUIRED COMPONENTS Widgets)
    qt_standard_project_setup()
    enable_testing()
endif()

add_library(chores-store STATIC chorestore.h chorestore.cpp)
target_link_libraries(chores-store PUBLIC Qt6::Gui)

qt_add_executable(chores main.cpp)
target_link_libraries(chores PRIVATE chores-store Qt6::Widgets Sonde::Widgets)
set_target_properties(chores PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)

qt_add_executable(chores-tests chorestore_test.cpp)
target_link_libraries(chores-tests PRIVATE chores-store)
set_target_properties(chores-tests PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
if(PROJECT_IS_TOP_LEVEL)
    add_test(NAME chores-tests COMMAND chores-tests)
endif()
