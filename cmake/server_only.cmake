# Use the usual engine targets with packages from the container distribution.
# Only the network TLS provider needs a newer version than the distribution.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT BUILD_SERVER)
    message(FATAL_ERROR "BK2_SERVER_ONLY requires Linux and BUILD_SERVER=ON")
endif()
find_package(Threads REQUIRED)
find_package(Boost 1.85 CONFIG REQUIRED COMPONENTS filesystem)
find_package(fmt CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(ZLIB REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MARIADB REQUIRED IMPORTED_TARGET libmariadb)

# These Boost components are header-only in packaged Boost.
foreach(component predef uuid interprocess math)
    if(NOT TARGET Boost::${component})
        add_library(Boost::${component} ALIAS Boost::headers)
    endif()
endforeach()
add_library(zlib ALIAS ZLIB::ZLIB)
add_library(sqlite3 ALIAS SQLite::SQLite3)
add_library(mariadbclient ALIAS PkgConfig::MARIADB)

include(cmake/online_openssl.cmake)
include(cmake/runtimedlls.cmake)
include(cmake/versioninfo.cmake)
include(cmake/exportheader.cmake)
include(cmake/symbols.cmake)
include(cmake/pch.cmake)
include(cmake/warnings.cmake)
include(cmake/bk2_targets.cmake)
include(cmake/musl-libm.cmake)

# Resolve the private engine libraries next to Server without LD_LIBRARY_PATH.
set(CMAKE_INSTALL_RPATH "$ORIGIN")
add_link_options(-Wl,-z,relro,-z,now)
set(engine Versions/Temporary/Engine/Sources)
include_directories("${CMAKE_SOURCE_DIR}/${engine}")
foreach(module MemoryLib Misc System Net Server_Client_Common Server)
    add_subdirectory("${engine}/${module}")
endforeach()

# System/DB.h declares a few libdb functions. The lobby never calls them.
generate_export_header(System BASE_NAME libdb EXPORT_FILE_NAME "${EXPORT_HEADER_DIR}/libdb_export.h")
