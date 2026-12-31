include_guard(GLOBAL)

if(NOT TARGET conduit::conduit)
    # Conduit is a separate upstream project, including its native UWP backend.
    # Prefer the matching source archive if the three trees were unpacked together.
    set(_local_default "")
    if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../../conduit-main/CMakeLists.txt")
        get_filename_component(_local_default "${CMAKE_CURRENT_LIST_DIR}/../../conduit-main" ABSOLUTE)
    endif()
    set(PERLIN_CONDUIT_DIR "${_local_default}" CACHE PATH "Optional separate local Conduit checkout")
    unset(_local_default)
    # An older build folder keeps the commit that was pinned then.
    if(DEFINED PERLIN_CONDUIT_PINNED AND PERLIN_CONDUIT_TAG STREQUAL PERLIN_CONDUIT_PINNED)
        unset(PERLIN_CONDUIT_TAG CACHE)
        unset(PERLIN_CONDUIT_PINNED CACHE)
    endif()
    set(PERLIN_CONDUIT_TAG "main" CACHE STRING "Conduit Git commit, branch or tag")
    set(CONDUIT_BUILD_TESTS OFF CACHE BOOL "Build Conduit tests")
    set(CONDUIT_INSTALL OFF CACHE BOOL "Generate Conduit install target")
    if(PERLIN_CONDUIT_DIR)
        add_subdirectory("${PERLIN_CONDUIT_DIR}" "${CMAKE_BINARY_DIR}/_deps/conduit-build")
    else()
        include(FetchContent)
        FetchContent_Declare(conduit
            GIT_REPOSITORY https://github.com/theperlinproject/conduit.git
            GIT_TAG "${PERLIN_CONDUIT_TAG}")
        FetchContent_MakeAvailable(conduit)
    endif()
endif()

if(PERLIN_UWP)
    get_target_property(_perlin_conduit_features conduit::conduit INTERFACE_COMPILE_DEFINITIONS)
    if(NOT "CONDUIT_HAS_UWP=1" IN_LIST _perlin_conduit_features)
        message(FATAL_ERROR "Xbox requires Conduit with native WindowsStore support. Update the separate Conduit repository or select its UWP-capable commit with PERLIN_CONDUIT_TAG/PERLIN_CONDUIT_DIR.")
    endif()
    unset(_perlin_conduit_features)
endif()
