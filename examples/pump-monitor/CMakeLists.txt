qt_add_executable(pump-monitor main.cpp)
target_link_libraries(pump-monitor PRIVATE QtMcp::Widgets QtMcp::Quick Qt6::Network)
set_target_properties(pump-monitor PROPERTIES MACOSX_BUNDLE OFF)
