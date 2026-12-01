qt_add_library(QtMcpGui ${QTMCP_LIBRARY_TYPE}
    qtmcp/guiintegration.h
    qtmcp/guitools.h
    guiintegration.cpp
    windowtools.cpp
    overflowtools_p.h
    overflowtools.cpp
    inputtools.cpp
    actiontools.cpp
    modeltools.cpp
)
add_library(QtMcp::Gui ALIAS QtMcpGui)

generate_export_header(QtMcpGui
    BASE_NAME QTMCP_GUI
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/qtmcp/qtmcp_gui_export.h)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(QtMcpGui PUBLIC QTMCP_GUI_STATIC_DEFINE)
endif()

target_include_directories(QtMcpGui PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

target_link_libraries(QtMcpGui PUBLIC QtMcp::Core Qt6::Gui)
