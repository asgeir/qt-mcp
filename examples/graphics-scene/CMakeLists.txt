qt_add_executable(sonde-graphics-scene main.cpp)
target_link_libraries(sonde-graphics-scene PRIVATE Sonde::Widgets)
set_target_properties(sonde-graphics-scene PROPERTIES MACOSX_BUNDLE OFF)
