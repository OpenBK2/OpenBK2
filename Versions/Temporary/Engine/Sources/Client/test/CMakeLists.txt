# Exercise internal connection queues and a complete local UDP peer handshake
# without introducing public DLL exports solely for tests.
add_unit_test(ClientConnectionRemoval MemoryLib Misc Net Server_Client_Common System fmt::fmt-header-only SOURCES
    PeerGamePacketReader.cpp
    ../Connection.cpp
    ../ConnectionEffort.cpp
    ../ConnectionEffortInternal.cpp
    ../ConnectionInternal.cpp
    ../ConnectServerProcessor.cpp
    ../LinksManager.cpp
    ../PlayGameProcessor.cpp
    ../PeerSessions.cpp
    ../PeerPaths.cpp)
target_compile_definitions(ClientConnectionRemoval_test PRIVATE CLIENT_STATIC_DEFINE)
bk2_configure_udp_trace(ClientConnectionRemoval_test)
if(WIN32)
    target_link_libraries(ClientConnectionRemoval_test PRIVATE winapi)
endif()
