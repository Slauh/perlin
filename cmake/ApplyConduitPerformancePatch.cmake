# All blank lines in this diff are empty context lines. Restore their
# unified-diff prefix even if an editor stripped trailing spaces.
file(READ "${PATCH_FILE}" _patch)
string(REPLACE "\r\n" "\n" _patch "${_patch}")
string(REPLACE "\n\n" "\n \n" _patch "${_patch}")

# Force LF on disk. file(WRITE) can reintroduce CRLF on Windows.
# Substitute the patch once so any C++ or CMake syntax stays literal.
string(RANDOM LENGTH 12 _suffix)
set(_normalized "${CMAKE_CURRENT_BINARY_DIR}/conduit-${_suffix}.patch")
file(CONFIGURE OUTPUT "${_normalized}" CONTENT "@_patch@" @ONLY NEWLINE_STYLE UNIX)
execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${_normalized}"
    RESULT_VARIABLE _already_applied OUTPUT_QUIET ERROR_QUIET)
if(NOT _already_applied EQUAL 0)
    execute_process(COMMAND "${GIT_EXECUTABLE}" apply --whitespace=nowarn "${_normalized}"
                    RESULT_VARIABLE _result ERROR_VARIABLE _error)
endif()
file(REMOVE "${_normalized}")
if(NOT _already_applied EQUAL 0 AND NOT _result EQUAL 0)
    message(FATAL_ERROR "Could not apply ${PATCH_FILE} to Conduit. ${_error}")
endif()
