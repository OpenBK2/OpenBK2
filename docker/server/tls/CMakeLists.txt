# Keep the expensive OpenSSL build in its own Docker layer. Reuse the
# project's release, checksum, platform settings and installation layout.
cmake_minimum_required(VERSION 3.23)
project(LobbyTLS LANGUAGES C)
include(cmake/online_openssl.cmake)
