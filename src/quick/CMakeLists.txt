qt_add_library(SondeQuick ${SONDE_LIBRARY_TYPE}
    sonde/quickintegration.h
    sonde/qmlwindowtools.h
    sonde/qmltools.h
    sonde/qmltemplatetrust.h
    quickintegration_p.h
    quickintegration.cpp
    qmlwindowtools.cpp
    qmltemplatetools.cpp
    qmltools.cpp
    qmltemplates_p.h
    qmltemplates.cpp
    qmlbindingtools.cpp
    qmldebugclient_p.h
    qmldebugclient.cpp
)
add_library(Sonde::Quick ALIAS SondeQuick)

generate_export_header(SondeQuick
    BASE_NAME SONDE_QUICK
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/sonde/sonde_quick_export.h)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(SondeQuick PUBLIC SONDE_QUICK_STATIC_DEFINE)
endif()

target_include_directories(SondeQuick PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

target_link_libraries(SondeQuick PUBLIC Sonde::Gui Qt6::Quick Qt6::Qml)
