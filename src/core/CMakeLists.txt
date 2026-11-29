qt_add_library(QtMcpCore ${QTMCP_LIBRARY_TYPE}
    qtmcp/server.h
    qtmcp/types.h
    qtmcp/eventsource.h
    qtmcp/logeventsource.h
    qtmcp/objecttree.h
    qtmcp/introspectiontools.h
    qtmcp/schema.h
    qtmcp/stalleventsource.h
    server_p.h
    httpparser_p.h
    httpparser.cpp
    server.cpp
    types.cpp
    events.cpp
    eventsource.cpp
    logeventsource.cpp
    httptransport.cpp
    localtransport.cpp
    objecttree.cpp
    introspectiontools.cpp
    signaltools.cpp
    statetools.cpp
    stalleventsource.cpp
)
add_library(QtMcp::Core ALIAS QtMcpCore)

generate_export_header(QtMcpCore
    BASE_NAME QTMCP_CORE
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/qtmcp/qtmcp_core_export.h)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(QtMcpCore PUBLIC QTMCP_CORE_STATIC_DEFINE)
endif()

target_include_directories(QtMcpCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR})

target_link_libraries(QtMcpCore PUBLIC Qt6::Core Qt6::Network)
