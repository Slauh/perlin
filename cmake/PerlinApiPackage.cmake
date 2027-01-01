include_guard(GLOBAL)

set(PERLIN_API_SOURCE_DIR "" CACHE PATH "Local perlin-api checkout to build against instead of fetching it")
set(PERLIN_API_TAG "b39f5d047a1f191b84ab950fdecb59b26134af13" CACHE STRING "Remote perlin-api commit or tag")
if(NOT PERLIN_API_SOURCE_DIR AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/../../perlin-api-main/host/LuauRuntime.cpp")
    get_filename_component(PERLIN_API_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../perlin-api-main" ABSOLUTE)
endif()
if(PERLIN_API_SOURCE_DIR)
    get_filename_component(perlin_api_SOURCE_DIR "${PERLIN_API_SOURCE_DIR}" ABSOLUTE)
else()
    include(FetchContent)
    FetchContent_Declare(perlin_api
        GIT_REPOSITORY https://github.com/theperlinproject/perlin-api.git
        GIT_TAG "${PERLIN_API_TAG}"
        SOURCE_SUBDIR no-cmake-project)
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
include("${perlin_api_SOURCE_DIR}/cmake/PerlinLuau.cmake")
