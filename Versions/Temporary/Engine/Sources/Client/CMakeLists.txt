project(Client)
option(BK2_DIRECT_UDP_TRACE "Trace Direct UDP handshakes including private and public IP addresses (playtests only)" OFF)

# The connection test builds the client sources directly. Keep both targets on
# the same setting and leave the file writer out of ordinary builds entirely.
function(bk2_configure_udp_trace target)
    target_compile_definitions(${target} PRIVATE BK2_DIRECT_UDP_TRACE=$<BOOL:${BK2_DIRECT_UDP_TRACE}>)
    if(BK2_DIRECT_UDP_TRACE)
        target_sources(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/DirectUDPLog.cpp")
        if(WIN32)
            target_link_libraries(${target} PRIVATE Ws2_32)
        endif()
    endif()
endfunction()

set(SOURCES
    Connection.cpp
    ConnectionEffort.cpp
    ConnectionEffortInternal.cpp
    ConnectionInternal.cpp
    ConnectServerProcessor.cpp
    LANClient.cpp
    LinksManager.cpp
    PlayGameProcessor.cpp
    PeerSessions.cpp
    PeerPaths.cpp
    ServerClient.cpp
    StdAfx.cpp
)
bk2_add_library(Client SHARED ${SOURCES})
bk2_configure_udp_trace(Client)
target_link_libraries(Client PRIVATE MemoryLib Misc Net Server_Client_Common System fmt::fmt-header-only)
if(WIN32)
    target_link_libraries(Client PRIVATE winapi)
endif()
add_subdirectory(test)
