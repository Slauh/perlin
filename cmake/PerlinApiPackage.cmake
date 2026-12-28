include_guard(GLOBAL)

set(PERLIN_API_SOURCE_DIR "" CACHE PATH "Local perlin-api checkout to build against instead of fetching it")
set(PERLIN_API_TAG "main" CACHE STRING "Remote perlin-api revision when no local SDK is available")
if(PERLIN_API_SOURCE_DIR)
    get_filename_component(perlin_api_SOURCE_DIR "${PERLIN_API_SOURCE_DIR}" ABSOLUTE)
elseif(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../vendor/perlin-api/cmake/PerlinApi.cmake")
    get_filename_component(perlin_api_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../vendor/perlin-api" ABSOLUTE)
else()
    include(FetchContent)
    FetchContent_Declare(perlin_api
        GIT_REPOSITORY https://github.com/theperlinproject/perlin-api.git
        GIT_TAG ${PERLIN_API_TAG}
        SOURCE_SUBDIR no-cmake-project)
    FetchContent_MakeAvailable(perlin_api)
endif()
message(STATUS "perlin-api: ${perlin_api_SOURCE_DIR}")
include("${perlin_api_SOURCE_DIR}/cmake/PerlinApi.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/PerlinApiContract.cmake")
perlin_check_api_contract("${PERLIN_API_DIR}")
