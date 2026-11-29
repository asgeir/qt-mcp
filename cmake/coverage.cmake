# Runs the test suite with profiling enabled, merges the profiles and prints a
# line/function/region coverage report for the library sources.
#
# Invoked by the 'coverage' target with BUILD_DIR, SOURCE_DIR, CTEST,
# LLVM_COV, LLVM_PROFDATA and BINARIES defined.

set(out "${BUILD_DIR}/coverage")
file(REMOVE_RECURSE "${out}")
file(MAKE_DIRECTORY "${out}")

set(ENV{LLVM_PROFILE_FILE} "${out}/%p-%m.profraw")
execute_process(COMMAND "${CTEST}" --output-on-failure
                WORKING_DIRECTORY "${BUILD_DIR}"
                RESULT_VARIABLE test_result)

file(GLOB raw "${out}/*.profraw")
if(NOT raw)
    message(FATAL_ERROR "No coverage profiles were written")
endif()
execute_process(COMMAND "${LLVM_PROFDATA}" merge -sparse ${raw} -o "${out}/merged.profdata"
                COMMAND_ERROR_IS_FATAL ANY)

string(REPLACE "|" ";" BINARIES "${BINARIES}")
set(objects)
list(GET BINARIES 0 first)
list(REMOVE_AT BINARIES 0)
foreach(b IN LISTS BINARIES)
    list(APPEND objects -object "${b}")
endforeach()

# Library code only: tests, examples, the bridge, generated and third-party
# code are excluded.
set(ignore "(${BUILD_DIR}|${SOURCE_DIR}/(tests|examples|tools)|/_deps/|/opt/homebrew/|/usr/)")
execute_process(COMMAND "${LLVM_COV}" report "${first}" ${objects}
                        -instr-profile=${out}/merged.profdata
                        -ignore-filename-regex=${ignore}
                COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${LLVM_COV}" show "${first}" ${objects}
                        -instr-profile=${out}/merged.profdata
                        -ignore-filename-regex=${ignore}
                        -format=html -output-dir=${out}/html
                COMMAND_ERROR_IS_FATAL ANY)
message(STATUS "HTML report: ${out}/html/index.html")

if(NOT test_result EQUAL 0)
    message(FATAL_ERROR "Tests failed")
endif()
