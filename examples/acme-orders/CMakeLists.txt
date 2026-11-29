qt_add_executable(acme-orders main.cpp)
target_link_libraries(acme-orders PRIVATE QtMcp::Widgets)
set_target_properties(acme-orders PROPERTIES MACOSX_BUNDLE OFF)
