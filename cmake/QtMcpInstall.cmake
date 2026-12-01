# Installing QtMcp, and the CMake package find_package(QtMcp) uses (design 0025).

include(CMakePackageConfigHelpers)

set(QTMCP_PACKAGE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/QtMcp")

# The libraries that were built, as component name and target.
function(_qtmcp_libraries out_components)
    set(components)
    foreach(component Core Gui Widgets Quick)
        if(TARGET QtMcp${component})
            list(APPEND components ${component})
        endif()
    endforeach()
    set(${out_components} ${components} PARENT_SCOPE)
endfunction()

# Properties every library gets, installed or not: its exported name (QtMcp::Core, ...),
# its version, Qt's Debug postfix on Windows, and an RPATH to find the other libraries.
function(qtmcp_set_library_properties)
    _qtmcp_libraries(components)
    if(APPLE)
        set(rpath "@loader_path")
    else()
        set(rpath "$ORIGIN")
    endif()
    foreach(component IN LISTS components)
        set_target_properties(QtMcp${component} PROPERTIES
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
            set_target_properties(QtMcp${component} PROPERTIES DEBUG_POSTFIX d)
        endif()
    endforeach()
endfunction()

# Installs the libraries, public headers, qtmcp-bridge, the agent-loop scripts and the
# files they read, and the package files.
function(qtmcp_install)
    _qtmcp_libraries(components)
    set(libraries)
    foreach(component IN LISTS components)
        list(APPEND libraries QtMcp${component})
        string(TOLOWER ${component} dir)
        # Only the public headers: the private *_p.h ones stay next to the sources.
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/src/${dir}/qtmcp"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
            FILES_MATCHING PATTERN "*.h")
        install(FILES "${PROJECT_BINARY_DIR}/src/${dir}/qtmcp/qtmcp_${dir}_export.h"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qtmcp")
    endforeach()

    install(TARGETS ${libraries} EXPORT QtMcpTargets
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    if(TARGET qtmcp-bridge)
        # Keep the RPATH to Qt's library directory (see above).
        set_target_properties(qtmcp-bridge PROPERTIES INSTALL_RPATH_USE_LINK_PATH ON)
        install(TARGETS qtmcp-bridge EXPORT QtMcpTargets RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    endif()

    # The agent loop (design 0010). qtmcp-run reads the word list to compute the same
    # instance keys as the library, and finds qtmcp-bridge next to itself.
    install(PROGRAMS
        "${PROJECT_SOURCE_DIR}/tools/qtmcp-run"
        "${PROJECT_SOURCE_DIR}/tools/mcpcall.py"
        "${PROJECT_SOURCE_DIR}/tools/qtmcp-docker-bridge"
        DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(FILES
        "${PROJECT_SOURCE_DIR}/src/core/wordlist/bip39-english.txt"
        "${PROJECT_SOURCE_DIR}/src/core/wordlist/LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/qtmcp/wordlist")
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/templates/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/qtmcp/templates")
    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION "${CMAKE_INSTALL_DOCDIR}")

    install(EXPORT QtMcpTargets NAMESPACE QtMcp:: DESTINATION "${QTMCP_PACKAGE_DIR}")

    # Read by QtMcpConfig.cmake.in.
    set(QTMCP_INSTALLED_COMPONENTS ${components})
    set(QTMCP_QT_VERSION ${Qt6_VERSION})
    configure_package_config_file(
        "${PROJECT_SOURCE_DIR}/cmake/QtMcpConfig.cmake.in"
        "${PROJECT_BINARY_DIR}/QtMcpConfig.cmake"
        INSTALL_DESTINATION "${QTMCP_PACKAGE_DIR}")
    # 0.x: a minor release may change the API, so 0.5.x only satisfies a request for 0.5.
    write_basic_package_version_file(
        "${PROJECT_BINARY_DIR}/QtMcpConfigVersion.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMinorVersion)
    install(FILES
        "${PROJECT_BINARY_DIR}/QtMcpConfig.cmake"
        "${PROJECT_BINARY_DIR}/QtMcpConfigVersion.cmake"
        DESTINATION "${QTMCP_PACKAGE_DIR}")
endfunction()
