qt_add_executable(qtmcp-bridge main.cpp)
target_link_libraries(qtmcp-bridge PRIVATE Qt6::Core Qt6::Network)
set_target_properties(qtmcp-bridge PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
