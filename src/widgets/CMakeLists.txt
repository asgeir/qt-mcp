qt_add_library(QtMcpWidgets ${QTMCP_LIBRARY_TYPE}
    qtmcp/widgetsintegration.h
    widgetsintegration.cpp
)
add_library(QtMcp::Widgets ALIAS QtMcpWidgets)

generate_export_header(QtMcpWidgets
    BASE_NAME QTMCP_WIDGETS
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/qtmcp/qtmcp_widgets_export.h)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(QtMcpWidgets PUBLIC QTMCP_WIDGETS_STATIC_DEFINE)
endif()

target_include_directories(QtMcpWidgets PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

target_link_libraries(QtMcpWidgets PUBLIC QtMcp::Gui Qt6::Widgets)
