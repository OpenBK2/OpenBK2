project(Misc)
set(SOURCES
    BSUtil.cpp
    Geom.cpp
    HPTimer.cpp
    PlaneGeometry.cpp
    Progress.cpp
    Spline.cpp
    stdafx.cpp
    StrProc.cpp
    Tools.cpp
    Win32Random.cpp
)
if(WIN32)
    list(APPEND SOURCES
    BSUInit.cpp
    Asserts.cpp
    BSAssertDialog.cpp
    BSDialogFunctions.cpp
    BSExceptionDialog.cpp
)
endif()
bk2_add_library(Misc SHARED ${SOURCES})
target_link_libraries(Misc PRIVATE MemoryLib)
target_link_libraries(Misc PUBLIC Boost::math fmt::fmt-header-only)
# Misc/DetMath.h, the deterministic sin, cos, atan2 and friends, calls musl_libm
# inline, so everything that includes it links it.
target_link_libraries(Misc PUBLIC musl_libm)
if(WIN32)
    target_link_libraries(Misc PRIVATE Comctl32 winapi)
endif()

if(NOT BK2_SERVER_ONLY)
    add_subdirectory(test)
endif()
