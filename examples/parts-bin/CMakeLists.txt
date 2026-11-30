qt_add_executable(parts-bin main.cpp)
target_link_libraries(parts-bin PRIVATE QtMcp::Widgets QtMcp::Quick)
set_target_properties(parts-bin PROPERTIES MACOSX_BUNDLE OFF)
