qt_add_executable(qtmcp-quick-demo main.cpp)
qt_add_qml_module(qtmcp-quick-demo
    URI QtMcpDemo
    VERSION 1.0
    QML_FILES Main.qml
)
target_link_libraries(qtmcp-quick-demo PRIVATE QtMcp::Quick Qt6::Qml)
set_target_properties(qtmcp-quick-demo PROPERTIES MACOSX_BUNDLE OFF)
