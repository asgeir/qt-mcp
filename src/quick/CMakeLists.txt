qt_add_library(SondeQuick ${SONDE_LIBRARY_TYPE}
    sonde/quickintegration.h
    sonde/qmlwindowtools.h
    sonde/qmltools.h
    sonde/qmltemplatetrust.h
    quickintegration_p.h
    quickintegration.cpp
    handoverpanel_p.h
    handoverpanel.cpp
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

# Sonde's own template library, compiled in: the instruments and their value visualisers
# (design 0034). In a static build the resources are extra targets, installed with the library.
qt_add_resources(SondeQuick sonde_instruments
    PREFIX /sonde/instruments
    BASE instruments
    FILES
        instruments/strip-chart.qml
        instruments/timeline.qml
        instruments/inspector.qml
        instruments/model-table.qml
        instruments/components/ValueCell.qml
        instruments/components/RectView.qml
        instruments/components/values/bool.qml
        instruments/components/values/QColor.qml
        instruments/components/values/QImage.qml
        instruments/components/values/QRect.qml
        instruments/components/values/QRectF.qml
        instruments/components/values/QSize.qml
        instruments/components/values/QSizeF.qml
    OUTPUT_TARGETS _sonde_quick_resources)
set_property(TARGET SondeQuick PROPERTY SONDE_RESOURCE_TARGETS "${_sonde_quick_resources}")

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
