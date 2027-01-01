project(Net)
# The DLL, probe and transport tests compile the same driver with different
# export definitions. Keep its sources and link requirements together.
add_library(NetTransportSources INTERFACE)
target_sources(NetTransportSources INTERFACE
    SecureDatagram.cpp
    LinksManager.cpp
    NetA4.cpp
    NetAcks.cpp
    NetAddress.cpp
    NetInterfaces.cpp
    NetLogin.cpp
    NetLowest.cpp
    NetPeer2Peer.cpp
    NetServerInfo.cpp
    NetStream.cpp
)
target_link_libraries(NetTransportSources INTERFACE MemoryLib Misc System fmt::fmt-header-only OnlineTLS)
if(WIN32)
    target_link_libraries(NetTransportSources INTERFACE Ws2_32 Iphlpapi)
endif()

bk2_add_library(Net SHARED OnlinePassword.cpp stdafx.cpp)
# NetInterfaces.cpp needs winsock2.h for IP Helper on Windows, and the stdafx.h
# prelude brings in winsock.h, which winsock2.h cannot follow. See its header.
set_source_files_properties(NetInterfaces.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_link_libraries(Net PRIVATE NetTransportSources)
if(NOT BK2_SERVER_ONLY)
    add_subdirectory(test)
    add_subdirectory(probe)
endif()
