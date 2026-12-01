qt_add_executable(sonde-quick-demo main.cpp)
qt_add_qml_module(sonde-quick-demo
    URI SondeDemo
    VERSION 1.0
    QML_FILES Main.qml
)
target_link_libraries(sonde-quick-demo PRIVATE Sonde::Quick Qt6::Qml)
set_target_properties(sonde-quick-demo PROPERTIES MACOSX_BUNDLE OFF)
