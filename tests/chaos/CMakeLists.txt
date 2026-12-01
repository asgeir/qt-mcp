# The chaos test (design 0029). Built only with SONDE_BUILD_CHAOS, which tests/chaos/Dockerfile
# turns on: it runs random actions nobody has read, so only in a disposable container.
find_package(Qt6 6.8 REQUIRED COMPONENTS Qml Quick Widgets)
qt_add_executable(sonde_chaos_tests main.cpp)
target_link_libraries(sonde_chaos_tests PRIVATE Sonde::Widgets Sonde::Quick Qt6::Qml Qt6::Quick)
set_target_properties(sonde_chaos_tests PROPERTIES MACOSX_BUNDLE OFF WIN32_EXECUTABLE OFF)
