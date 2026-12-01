qt_add_executable(pump-monitor main.cpp)
target_link_libraries(pump-monitor PRIVATE Sonde::Widgets Sonde::Quick Qt6::Network)
set_target_properties(pump-monitor PROPERTIES MACOSX_BUNDLE OFF)
