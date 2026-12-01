# Notebook: an automation interface done the way a release build should
# (notes/guide/release.md, design 0033). It links Sonde::Core only: none of the built-in
# tools, which would let a client do anything the application can.
find_package(Qt6 6.8 REQUIRED COMPONENTS Gui Widgets)

# The notes and the automation interface, without the window: the application and its
# tests (tests/notebook/) both use them.
qt_add_library(notebook-core STATIC
    notesstore.h notesstore.cpp
    automation.h automation.cpp)
target_include_directories(notebook-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(notebook-core PUBLIC Sonde::Core Qt6::Gui)

qt_add_executable(notebook main.cpp)
target_link_libraries(notebook PRIVATE notebook-core Qt6::Widgets)
set_target_properties(notebook PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE ON)
