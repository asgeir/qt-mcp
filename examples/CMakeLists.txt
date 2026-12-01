if(TARGET SondeWidgets)
    add_subdirectory(widgets)
    add_subdirectory(acme-orders)
endif()
if(TARGET SondeQuick)
    find_package(Qt6 6.8 QUIET COMPONENTS Qml)
    if(Qt6Qml_FOUND)
        add_subdirectory(quick)
    endif()
    if(TARGET SondeWidgets)
        add_subdirectory(pump-monitor) # uses ui_open_qml, so it needs both
        add_subdirectory(parts-bin) # the same
    endif()
endif()
