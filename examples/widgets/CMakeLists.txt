qt_add_executable(qtmcp-widgets-demo main.cpp)
target_link_libraries(qtmcp-widgets-demo PRIVATE QtMcp::Widgets)
# ui_open_qml (agent-made QML windows) needs Qt Quick; a Widgets app can link it in debug builds.
if(TARGET QtMcpQuick)
    target_link_libraries(qtmcp-widgets-demo PRIVATE QtMcp::Quick)
    target_compile_definitions(qtmcp-widgets-demo PRIVATE QTMCP_DEMO_QML_WINDOWS)
endif()
set_target_properties(qtmcp-widgets-demo PROPERTIES MACOSX_BUNDLE OFF)
