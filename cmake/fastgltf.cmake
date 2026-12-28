include(FetchContent)

# fastgltf 0.9 is the final release with C++17 support, matching the engine's
# language level. The game owns its materials, textures and test infrastructure.
set(FASTGLTF_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(FASTGLTF_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FASTGLTF_ENABLE_DOCS OFF CACHE BOOL "" FORCE)

# The pin, named once. fastgltf publishes no version macro in its headers, so
# this is the only place that knows which one the build uses, and the editor's
# build details report it from here (MapEditorLib/BuildDetailsWx.cpp). Change
# both the tag and this together.
set(FASTGLTF_VERSION "0.9.0")

# fastgltf 0.9.0 downloads simdjson.h and simdjson.cpp separately and checks
# only the header. An empty .cpp then compiles and fails at link time. Fetch
# the matching pair in one verified archive and skip simdjson's own build.
if(NOT TARGET simdjson::simdjson)
    find_package(simdjson CONFIG QUIET)
endif()
if(NOT TARGET simdjson::simdjson)
    set(SIMDJSON_TARGET_VERSION "3.12.3")
    FetchContent_Declare(
            simdjson
            URL https://github.com/simdjson/simdjson/archive/refs/tags/v${SIMDJSON_TARGET_VERSION}.tar.gz
            URL_HASH SHA256=d0af071f2f4187d8b26b556e83ef832b634bd5feb4e2f537b9dabbd334d4e334
            DOWNLOAD_EXTRACT_TIMESTAMP OFF
            SOURCE_SUBDIR include
    )
    FetchContent_MakeAvailable(simdjson)

    # Keep the implementation inside fastgltf.dll, as in its bundled build.
    add_library(simdjson::simdjson INTERFACE IMPORTED)
    target_sources(simdjson::simdjson INTERFACE "${simdjson_SOURCE_DIR}/singleheader/simdjson.cpp")
    target_include_directories(simdjson::simdjson INTERFACE "${simdjson_SOURCE_DIR}/singleheader")
endif()

FetchContent_Declare(
        fastgltf
        GIT_REPOSITORY https://github.com/spnda/fastgltf.git
        GIT_TAG v${FASTGLTF_VERSION}
        GIT_PROGRESS TRUE
)

FetchContent_MakeAvailable(fastgltf)

# fastgltf links the supplied target privately. Our glTF extras callbacks
# also include simdjson.h, but must not compile simdjson.cpp a second time.
target_include_directories(fastgltf INTERFACE
        "$<BUILD_INTERFACE:$<TARGET_PROPERTY:simdjson::simdjson,INTERFACE_INCLUDE_DIRECTORIES>>")
