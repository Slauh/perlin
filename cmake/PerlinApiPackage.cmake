include_guard(GLOBAL)

set(PERLIN_API_SOURCE_DIR "" CACHE PATH "Local perlin-api checkout to build against instead of fetching it")
set(_perlin_api_pin "d11c0e557400d1712644d04e743fce120b30670c")
set(PERLIN_API_TAG "" CACHE STRING "Override the pinned perlin-api commit or tag")
# Old build trees cached the previous default, which predates the Luau host.
if(PERLIN_API_TAG STREQUAL "b39f5d047a1f191b84ab950fdecb59b26134af13")
    set(PERLIN_API_TAG "" CACHE STRING "Override the pinned perlin-api commit or tag" FORCE)
endif()
if(NOT PERLIN_API_SOURCE_DIR AND NOT PERLIN_API_TAG AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/../../perlin-api-main/host/LuauRuntime.cpp")
    get_filename_component(PERLIN_API_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../perlin-api-main" ABSOLUTE)
endif()
if(PERLIN_API_SOURCE_DIR)
    get_filename_component(perlin_api_SOURCE_DIR "${PERLIN_API_SOURCE_DIR}" ABSOLUTE)
else()
    include(FetchContent)
    if(PERLIN_API_TAG)
        FetchContent_Declare(perlin_api
            GIT_REPOSITORY https://github.com/theperlinproject/perlin-api.git
            GIT_TAG "${PERLIN_API_TAG}"
            SOURCE_SUBDIR no-cmake-project)
    else()
        FetchContent_Declare(perlin_api
            URL "https://codeload.github.com/theperlinproject/perlin-api/tar.gz/${_perlin_api_pin}"
            URL_HASH SHA256=a86c2139f90b999164f6fe7a4367b10c79b245f8b28df7a4ac500d4d9dd4e1ec
            SOURCE_SUBDIR no-cmake-project)
    endif()
    FetchContent_MakeAvailable(perlin_api)
endif()
if(NOT EXISTS "${perlin_api_SOURCE_DIR}/cmake/PerlinApi.cmake")
    message(FATAL_ERROR "Invalid perlin-api checkout at ${perlin_api_SOURCE_DIR}. "
                        "Set PERLIN_API_SOURCE_DIR to the SDK root or clear it to fetch the SDK.")
endif()
message(STATUS "perlin-api: ${perlin_api_SOURCE_DIR}")
include("${perlin_api_SOURCE_DIR}/cmake/PerlinApi.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/PerlinApiContract.cmake")
perlin_check_api_contract("${PERLIN_API_DIR}")
unset(_perlin_api_pin)
