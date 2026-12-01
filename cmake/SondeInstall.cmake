# Installing Sonde, and the CMake package find_package(Sonde) uses (design 0025).

include(CMakePackageConfigHelpers)

set(SONDE_PACKAGE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/Sonde")

# The libraries that were built, as component name and target.
function(_sonde_libraries out_components)
    set(components)
    foreach(component Core Gui Widgets Quick)
        if(TARGET Sonde${component})
            list(APPEND components ${component})
        endif()
    endforeach()
    set(${out_components} ${components} PARENT_SCOPE)
endfunction()

# Properties every library gets, installed or not: its exported name (Sonde::Core, ...),
# its version, Qt's Debug postfix on Windows, and an RPATH to find the other libraries.
function(sonde_set_library_properties)
    _sonde_libraries(components)
    if(APPLE)
        set(rpath "@loader_path")
    else()
        set(rpath "$ORIGIN")
    endif()
    foreach(component IN LISTS components)
        set_target_properties(Sonde${component} PROPERTIES
            EXPORT_NAME ${component}
            VERSION ${PROJECT_VERSION}
            # Until 1.0 a minor release may change the ABI.
            SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
            INSTALL_RPATH "${rpath}"
            # And Qt's library directory, as it was linked: CMake drops the build RPATH
            # when installing, and a Qt outside the system paths would not be found.
            INSTALL_RPATH_USE_LINK_PATH ON)
        if(WIN32)
            # Debug and Release use different C++ runtimes on Windows, so a package
            # installs both, side by side, as Qt does.
            set_target_properties(Sonde${component} PROPERTIES DEBUG_POSTFIX d)
        endif()
    endforeach()
endfunction()

# Installs the libraries, public headers, sonde-bridge, the agent-loop scripts and the
# files they read, and the package files.
function(sonde_install)
    _sonde_libraries(components)
    set(libraries)
    foreach(component IN LISTS components)
        list(APPEND libraries Sonde${component})
        string(TOLOWER ${component} dir)
        # Only the public headers: the private *_p.h ones stay next to the sources.
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/src/${dir}/sonde"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
            FILES_MATCHING PATTERN "*.h")
        install(FILES "${PROJECT_BINARY_DIR}/src/${dir}/sonde/sonde_${dir}_export.h"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/sonde")
    endforeach()

    install(TARGETS ${libraries} EXPORT SondeTargets
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    if(TARGET sonde-bridge)
        # Keep the RPATH to Qt's library directory (see above).
        set_target_properties(sonde-bridge PROPERTIES INSTALL_RPATH_USE_LINK_PATH ON)
        install(TARGETS sonde-bridge EXPORT SondeTargets RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    endif()

    # The sonde command (designs 0010, 0028), with its version filled in. It reads the
    # word list to compute the same instance keys as the library, and finds sonde-bridge
    # next to itself. The old scripts run it, until 0.6.
    set(SONDE_VERSION ${PROJECT_VERSION})
    configure_file("${PROJECT_SOURCE_DIR}/tools/sonde" "${PROJECT_BINARY_DIR}/sonde" @ONLY)
    install(PROGRAMS
        "${PROJECT_BINARY_DIR}/sonde"
        "${PROJECT_SOURCE_DIR}/tools/qtmcp-run"
        "${PROJECT_SOURCE_DIR}/tools/mcpcall.py"
        "${PROJECT_SOURCE_DIR}/tools/qtmcp-docker-bridge"
        DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(FILES
        "${PROJECT_SOURCE_DIR}/src/core/wordlist/bip39-english.txt"
        "${PROJECT_SOURCE_DIR}/src/core/wordlist/LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/sonde/wordlist")
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/templates/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/sonde/templates")
    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION "${CMAKE_INSTALL_DOCDIR}")

    install(EXPORT SondeTargets NAMESPACE Sonde:: DESTINATION "${SONDE_PACKAGE_DIR}")

    # Read by SondeConfig.cmake.in.
    set(SONDE_INSTALLED_COMPONENTS ${components})
    set(SONDE_QT_VERSION ${Qt6_VERSION})
    configure_package_config_file(
        "${PROJECT_SOURCE_DIR}/cmake/SondeConfig.cmake.in"
        "${PROJECT_BINARY_DIR}/SondeConfig.cmake"
        INSTALL_DESTINATION "${SONDE_PACKAGE_DIR}")
    # 0.x: a minor release may change the API, so 0.5.x only satisfies a request for 0.5.
    write_basic_package_version_file(
        "${PROJECT_BINARY_DIR}/SondeConfigVersion.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMinorVersion)
    install(FILES
        "${PROJECT_BINARY_DIR}/SondeConfig.cmake"
        "${PROJECT_BINARY_DIR}/SondeConfigVersion.cmake"
        DESTINATION "${SONDE_PACKAGE_DIR}")
endfunction()
