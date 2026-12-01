qt_add_library(QtMcpQuick ${QTMCP_LIBRARY_TYPE}
    qtmcp/quickintegration.h
    qtmcp/qmlwindowtools.h
    qtmcp/qmltools.h
    qtmcp/qmltemplatetrust.h
    quickintegration_p.h
    quickintegration.cpp
    qmlwindowtools.cpp
    qmltools.cpp
    qmltemplates_p.h
    qmltemplates.cpp
    qmlbindingtools.cpp
    qmldebugclient_p.h
    qmldebugclient.cpp
)
add_library(QtMcp::Quick ALIAS QtMcpQuick)

generate_export_header(QtMcpQuick
    BASE_NAME QTMCP_QUICK
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/qtmcp/qtmcp_quick_export.h)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(QtMcpQuick PUBLIC QTMCP_QUICK_STATIC_DEFINE)
endif()

target_include_directories(QtMcpQuick PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

target_link_libraries(QtMcpQuick PUBLIC QtMcp::Gui Qt6::Quick Qt6::Qml)
