include(FetchContent)

# Use an installed GoogleTest if there is one, otherwise fetch a pinned release.
FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.17.0
    GIT_SHALLOW    TRUE
    FIND_PACKAGE_ARGS NAMES GTest CONFIG)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

add_library(sonde_test_support STATIC
    support/testsupport.h
    support/testsupport.cpp
    support/testobject.h
)
target_include_directories(sonde_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/support)
find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
target_link_libraries(sonde_test_support PUBLIC Sonde::Core Qt6::Test GTest::gtest)

# Seconds each test may take. Raised for slow builds, such as the ThreadSanitizer run
# (design 0032); a test that needs more than this anywhere else has a bug.
set(SONDE_TEST_TIMEOUT 60 CACHE STRING "Seconds each unit test may take")

# Adds a GoogleTest executable that runs with the offscreen QPA platform.
function(sonde_add_test name)
    qt_add_executable(${name} ${ARGN})
    set_target_properties(${name} PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
    target_link_libraries(${name} PRIVATE sonde_test_support)
    gtest_discover_tests(${name}
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${SONDE_TEST_TIMEOUT}
        DISCOVERY_TIMEOUT 60)
    # Every test again with the transports on a worker thread (design 0015):
    # SONDE_THREADED makes each Server start in WorkerThread mode.
    gtest_discover_tests(${name}
        TEST_SUFFIX ".worker"
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;SONDE_THREADED=1" TIMEOUT ${SONDE_TEST_TIMEOUT}
        DISCOVERY_TIMEOUT 60)
    set_property(GLOBAL APPEND PROPERTY SONDE_TEST_BINARIES $<TARGET_FILE:${name}>)
endfunction()

sonde_add_test(sonde_core_tests
    core/main.cpp
    core/test_types.cpp
    core/test_expected.cpp
    core/test_sessions.cpp
    core/test_server.cpp
    core/test_toolcall.cpp
    core/test_http.cpp
    core/test_local.cpp
    core/test_events.cpp
    core/test_objecttree.cpp
    core/test_introspection.cpp
    core/test_httpparser.cpp
    core/test_limits.cpp
    core/test_signals.cpp
    core/test_state.cpp
    core/test_stalls.cpp
    core/test_threading.cpp
    core/test_trust.cpp
)
target_include_directories(sonde_core_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/core)

# The sonde command's parts that need no processes (design 0030).
if(TARGET sonde_cli)
    sonde_add_test(sonde_cli_tests
        core/main.cpp
        cli/test_cli.cpp
    )
    target_link_libraries(sonde_cli_tests PRIVATE sonde_cli)
    target_include_directories(sonde_cli_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
endif()

# The notebook example's automation interface (examples/notebook/, design 0033).
if(TARGET notebook-core)
    sonde_add_test(sonde_notebook_tests
        core/main.cpp
        notebook/test_notebook.cpp
    )
    target_link_libraries(sonde_notebook_tests PRIVATE notebook-core)
endif()

if(TARGET SondeWidgets AND TARGET SondeQuick)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Qml)
    sonde_add_test(sonde_gui_tests
        gui/main.cpp
        gui/guifixture.h
        gui/test_windows.cpp
        gui/test_input.cpp
        gui/test_widgets.cpp
        gui/test_quick.cpp
        gui/test_qmlwindows.cpp
        gui/test_actions.cpp
        gui/test_models.cpp
        gui/test_layout.cpp
        gui/test_overflow.cpp
        gui/test_bindings.cpp
        gui/test_qmltemplates.cpp
        gui/test_catalogue.cpp
    )
    target_link_libraries(sonde_gui_tests PRIVATE Sonde::Widgets Sonde::Quick Qt6::Qml)
    target_include_directories(sonde_gui_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/quick)
    # The docs whose tool tables test_catalogue.cpp compares with tools/list.
    target_compile_definitions(sonde_gui_tests PRIVATE SONDE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
endif()

# The ticket-triage example (examples/ticket-triage): its ticket server, Chores' own
# tests, and that each bug planted in Chores still reproduces. No model or API key.
if(TARGET chores AND TARGET sonde-cli)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME TicketTriage.Example
        COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/examples/ticket-triage/check.py
                --sonde $<TARGET_FILE:sonde-cli> $<TARGET_FILE:chores> $<TARGET_FILE:chores-tests>)
    set_tests_properties(TicketTriage.Example PROPERTIES TIMEOUT 120)
endif()
