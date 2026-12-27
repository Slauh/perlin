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
    set(_perlin_conduit_base "ae6b9ddc7b8fc2a7ac26df7af13c8fb6d3a163d0")
    set(PERLIN_CONDUIT_TAG "${_perlin_conduit_base}" CACHE STRING "Conduit Git commit, branch or tag")
    set(CONDUIT_BUILD_TESTS OFF CACHE BOOL "Build Conduit tests")
    set(CONDUIT_INSTALL OFF CACHE BOOL "Generate Conduit install target")
    if(PERLIN_CONDUIT_DIR)
        add_subdirectory("${PERLIN_CONDUIT_DIR}" "${CMAKE_BINARY_DIR}/_deps/conduit-build")
    else()
        include(FetchContent)
        set(_perlin_conduit_patch "")
        if(PERLIN_CONDUIT_TAG STREQUAL _perlin_conduit_base OR PERLIN_CONDUIT_TAG STREQUAL "main")
            find_package(Git REQUIRED)
            set(_perlin_conduit_patch PATCH_COMMAND "${CMAKE_COMMAND}"
                "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
                "-DPATCH_FILE=${CMAKE_CURRENT_LIST_DIR}/conduit-render-performance.patch"
                -P "${CMAKE_CURRENT_LIST_DIR}/ApplyConduitPerformancePatch.cmake")
        endif()
        FetchContent_Declare(conduit
            GIT_REPOSITORY https://github.com/theperlinproject/conduit.git
            GIT_TAG ${PERLIN_CONDUIT_TAG}
            ${_perlin_conduit_patch})
        FetchContent_MakeAvailable(conduit)
        unset(_perlin_conduit_patch)
    endif()
    unset(_perlin_conduit_base)
endif()

if(PERLIN_UWP)
    get_target_property(_perlin_conduit_features conduit::conduit INTERFACE_COMPILE_DEFINITIONS)
    if(NOT "CONDUIT_HAS_UWP=1" IN_LIST _perlin_conduit_features)
        message(FATAL_ERROR "Xbox requires Conduit with native WindowsStore support. Update the separate Conduit repository or select its UWP-capable commit with PERLIN_CONDUIT_TAG/PERLIN_CONDUIT_DIR.")
    endif()
    unset(_perlin_conduit_features)
endif()
