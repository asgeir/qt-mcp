qt_add_library(SondeWidgets ${SONDE_LIBRARY_TYPE}
    sonde/widgetsintegration.h
    widgetsintegration.cpp
    handoverpanel_p.h
    handoverpanel.cpp
    graphicsitems_p.h
    graphicsitems.cpp
)
add_library(Sonde::Widgets ALIAS SondeWidgets)

generate_export_header(SondeWidgets
    BASE_NAME SONDE_WIDGETS
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/sonde/sonde_widgets_export.h)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(SondeWidgets PUBLIC SONDE_WIDGETS_STATIC_DEFINE)
endif()

target_include_directories(SondeWidgets PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

target_link_libraries(SondeWidgets PUBLIC Sonde::Gui Qt6::Widgets)
