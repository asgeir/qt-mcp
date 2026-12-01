qt_add_executable(sonde-bridge main.cpp)
target_link_libraries(sonde-bridge PRIVATE Qt6::Core Qt6::Network)
set_target_properties(sonde-bridge PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
