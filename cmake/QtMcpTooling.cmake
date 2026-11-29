# Developer tooling: coverage instrumentation, clang-tidy and doxygen targets.

# Fuzzing needs Clang's libFuzzer. Everything is built with coverage feedback and the
# address and undefined-behaviour sanitizers; only the fuzz targets link libFuzzer.
if(QTMCP_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "QTMCP_BUILD_FUZZERS requires Clang with libFuzzer (not Apple clang)")
    endif()
    add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)
endif()

if(QTMCP_COVERAGE)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "QTMCP_COVERAGE requires Clang (source-based coverage)")
    endif()
    add_compile_options(-fprofile-instr-generate -fcoverage-mapping)
    add_link_options(-fprofile-instr-generate)
endif()

# Finds an LLVM tool, preferring the one matching the compiler on Apple.
function(qtmcp_find_llvm_tool var name)
    if(APPLE)
        execute_process(COMMAND xcrun -f ${name} OUTPUT_VARIABLE path
                        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
    if(NOT path)
        find_program(path NAMES ${name} HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin)
    endif()
    set(${var} "${path}" PARENT_SCOPE)
endfunction()

function(qtmcp_add_tooling_targets)
    # --- coverage --------------------------------------------------------
    if(QTMCP_COVERAGE AND QTMCP_BUILD_TESTS)
        qtmcp_find_llvm_tool(LLVM_COV llvm-cov)
        qtmcp_find_llvm_tool(LLVM_PROFDATA llvm-profdata)
        get_property(test_binaries GLOBAL PROPERTY QTMCP_TEST_BINARIES)
        # Shared builds need the libraries as coverage objects too.
        foreach(lib QtMcpCore QtMcpGui QtMcpWidgets QtMcpQuick)
            if(TARGET ${lib} AND QTMCP_LIBRARY_TYPE STREQUAL "SHARED")
                list(APPEND test_binaries $<TARGET_FILE:${lib}>)
            endif()
        endforeach()
        # ';' would split the shell command; pass a '|'-separated list.
        string(REPLACE ";" "|" binaries_arg "${test_binaries}")
        add_custom_target(coverage
            COMMAND ${CMAKE_COMMAND}
                -DBUILD_DIR=${CMAKE_BINARY_DIR}
                -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
                -DCTEST=${CMAKE_CTEST_COMMAND}
                -DLLVM_COV=${LLVM_COV}
                -DLLVM_PROFDATA=${LLVM_PROFDATA}
                "-DBINARIES=${binaries_arg}"
                -P ${CMAKE_SOURCE_DIR}/cmake/coverage.cmake
            DEPENDS ${test_binaries}
            VERBATIM
            USES_TERMINAL
            COMMENT "Running tests and computing coverage")
    endif()

    # --- clang-tidy ------------------------------------------------------
    find_program(QTMCP_RUN_CLANG_TIDY NAMES run-clang-tidy
                 HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin)
    find_program(QTMCP_CLANG_TIDY NAMES clang-tidy
                 HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin)
    if(QTMCP_RUN_CLANG_TIDY AND QTMCP_CLANG_TIDY)
        set(extra_args)
        if(APPLE AND CMAKE_OSX_SYSROOT)
            list(APPEND extra_args -extra-arg=-isysroot${CMAKE_OSX_SYSROOT})
        endif()
        # Only our own sources; generated (moc, autogen) and third-party code is skipped.
        add_custom_target(clang-tidy
            COMMAND ${QTMCP_RUN_CLANG_TIDY}
                -clang-tidy-binary ${QTMCP_CLANG_TIDY}
                -p ${CMAKE_BINARY_DIR}
                -quiet
                ${extra_args}
                "^${CMAKE_SOURCE_DIR}/(src|tools|examples|tests)/.*\\.cpp$"
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
            VERBATIM
            USES_TERMINAL
            COMMENT "Running clang-tidy")
    endif()

    # --- doxygen ---------------------------------------------------------
    find_package(Doxygen QUIET)
    if(DOXYGEN_FOUND)
        add_custom_target(docs
            COMMAND ${CMAKE_COMMAND} -E env QTMCP_DOCS_OUT=${CMAKE_BINARY_DIR}/docs
                ${DOXYGEN_EXECUTABLE} ${CMAKE_SOURCE_DIR}/Doxyfile
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
            VERBATIM
            USES_TERMINAL
            COMMENT "Generating API documentation (warnings are errors)")
    endif()
endfunction()
