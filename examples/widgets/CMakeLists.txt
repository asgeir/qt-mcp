qt_add_executable(qtmcp-widgets-demo main.cpp)
target_link_libraries(qtmcp-widgets-demo PRIVATE QtMcp::Widgets)
set_target_properties(qtmcp-widgets-demo PROPERTIES MACOSX_BUNDLE OFF)
