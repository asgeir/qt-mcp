qt_add_executable(sonde-widgets-demo main.cpp)
target_link_libraries(sonde-widgets-demo PRIVATE Sonde::Widgets)
# ui_open_qml (agent-made QML windows) needs Qt Quick; a Widgets app can link it in debug builds.
if(TARGET SondeQuick)
    target_link_libraries(sonde-widgets-demo PRIVATE Sonde::Quick)
    target_compile_definitions(sonde-widgets-demo PRIVATE SONDE_DEMO_QML_WINDOWS)
endif()
set_target_properties(sonde-widgets-demo PROPERTIES MACOSX_BUNDLE OFF)
