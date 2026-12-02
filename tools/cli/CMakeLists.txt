# The sonde command (design 0030): QtCore and QtNetwork, and Sonde::Core's private code, so
# that it computes instance keys, paths and the trust store as the application does.

# Everything but main(), so the unit tests can link it too.
add_library(sonde_cli STATIC
    arguments.h
    arguments.cpp
    bridgecommand.h
    bridgecommand.cpp
    client.h
    client.cpp
    common.h
    common.cpp
    describe.h
    describe.cpp
    endpoints.h
    endpoints.cpp
    help.h
    help.cpp
    http.h
    http.cpp
    migrate.h
    migrate.cpp
    processes.h
    processinfo.cpp
    processstart.cpp
    processstop.cpp
    project.h
    project.cpp
    replaceprocess.h
    replaceprocess.cpp
    run.h
    run.cpp
    symbolize.h
    symbolize.cpp
    trustcommand.h
    trustcommand.cpp
)
target_include_directories(sonde_cli
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(sonde_cli PUBLIC Qt6::Core Qt6::Network Sonde::Core sonde_bridge_core)
target_compile_definitions(sonde_cli PRIVATE SONDE_VERSION_STRING="${PROJECT_VERSION}")

# Named sonde-cli, so it can't clash with an application's own sonde target; the program is
# sonde, at the top of the build directory, where templates find it (design 0030).
qt_add_executable(sonde-cli main.cpp)
target_link_libraries(sonde-cli PRIVATE sonde_cli)
target_compile_definitions(sonde-cli PRIVATE SONDE_VERSION_STRING="${PROJECT_VERSION}")
set_target_properties(sonde-cli PROPERTIES
    OUTPUT_NAME sonde
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    MACOSX_BUNDLE OFF
    WIN32_EXECUTABLE OFF)
