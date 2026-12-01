# The BIP39 English word list (wordlist/LICENSE), embedded for instanceKey().
# tools/qtmcp-run reads the same file, so the two compute the same keys.
set(_qtmcp_wordlist ${CMAKE_CURRENT_SOURCE_DIR}/wordlist/bip39-english.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_qtmcp_wordlist})
file(STRINGS ${_qtmcp_wordlist} _qtmcp_words)
list(LENGTH _qtmcp_words _qtmcp_word_count)
if(NOT _qtmcp_word_count EQUAL 2048)
    message(FATAL_ERROR "${_qtmcp_wordlist}: expected 2048 words, found ${_qtmcp_word_count}")
endif()
list(JOIN _qtmcp_words "\",\n    \"" _qtmcp_word_lines)
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/qtmcp_wordlist_p.h CONTENT [=[
#pragma once

/// @file qtmcp_wordlist_p.h
/// @brief Private, generated from src/core/wordlist/bip39-english.txt: the BIP39 English word list.

#include <array>

namespace QtMcp {

/// @brief The BIP39 English word list (MIT License; see src/core/wordlist/LICENSE).
inline constexpr std::array<const char *, 2048> kBip39English{
    "@_qtmcp_word_lines@",
};

} // namespace QtMcp
]=] @ONLY)

qt_add_library(QtMcpCore ${QTMCP_LIBRARY_TYPE}
    qtmcp/server.h
    qtmcp/types.h
    qtmcp/eventsource.h
    qtmcp/logeventsource.h
    qtmcp/objecttree.h
    qtmcp/introspectiontools.h
    qtmcp/schema.h
    qtmcp/stalleventsource.h
    qtmcp/instance.h
    server_p.h
    signalcapture_p.h
    instance_p.h
    ${CMAKE_CURRENT_BINARY_DIR}/qtmcp_wordlist_p.h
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
    signaltrace.cpp
    statetools.cpp
    stalleventsource.cpp
    instance.cpp
)
add_library(QtMcp::Core ALIAS QtMcpCore)

generate_export_header(QtMcpCore
    BASE_NAME QTMCP_CORE
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/qtmcp/qtmcp_core_export.h)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(QtMcpCore PUBLIC QTMCP_CORE_STATIC_DEFINE)
endif()

target_include_directories(QtMcpCore PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

target_link_libraries(QtMcpCore PUBLIC Qt6::Core Qt6::Network)
