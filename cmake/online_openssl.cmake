# DTLS 1.3 first shipped in OpenSSL 4.1. Use a private static build so
# the platform TLS used by MariaDB and other dependencies stays independent.
include(ExternalProject)
set(BK2_OPENSSL_ROOT "" CACHE PATH "Prebuilt static OpenSSL 4.1.1 prefix")

# FindPerl can return a cached MSYS or Cygwin Perl even in a Visual Studio
# environment. OpenSSL's VC targets require Perl with native Windows paths.
function(bk2_windows_openssl_perl output)
    find_package(Perl QUIET)
    cmake_path(CONVERT "$ENV{PATH}" TO_CMAKE_PATH_LIST bins)
    list(APPEND bins "C:/Strawberry/perl/bin" "C:/Perl/bin")

    # TeX Live ships a native Perl outside its public bin directory.
    find_program(tex_bin kpsewhich NO_CACHE)
    if(tex_bin)
        get_filename_component(tex_root "${tex_bin}/../../.." ABSOLUTE)
        list(APPEND bins "${tex_root}/tlpkg/tlperl/bin")
    endif()
    list(TRANSFORM bins APPEND "/perl.exe")
    list(PREPEND bins "${PERL_EXECUTABLE}")
    list(REMOVE_DUPLICATES bins)
    foreach(candidate IN LISTS bins)
        if(EXISTS "${candidate}")
            execute_process(COMMAND "${candidate}" -e "print $^O"
                OUTPUT_VARIABLE platform RESULT_VARIABLE status ERROR_QUIET)
            if(status EQUAL 0 AND platform STREQUAL "MSWin32")
                message(STATUS "OpenSSL Windows Perl: ${candidate}")
                set(${output} "${candidate}" PARENT_SCOPE)
                return()
            endif()
        endif()
    endforeach()
    message(FATAL_ERROR
        "OpenSSL requires native Windows Perl. Install Strawberry Perl or configure "
        "with -DPERL_EXECUTABLE=C:/path/to/native/perl.exe. MSYS and Cygwin Perl cannot build VC targets.")
endfunction()

function(bk2_online_tls)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    set(prefix "${BK2_OPENSSL_ROOT}")
    if(NOT prefix)
        set(prefix "${CMAKE_BINARY_DIR}/online-tls")
        set(configure_args no-shared no-tests no-docs no-module --libdir=lib "--prefix=${prefix}")
        if(WIN32)
            bk2_windows_openssl_perl(PERL_EXECUTABLE)
            find_program(OPENSSL_MAKE nmake REQUIRED)
            if(CMAKE_SIZEOF_VOID_P EQUAL 8)
                set(platform VC-WIN64A)
            else()
                set(platform VC-WIN32)
            endif()
            # Allow native VS builds without NASM. Disable nmake implicit rules.
            list(APPEND configure_args ${platform} no-asm)
            # OpenSSL's recursive install target quotes the CLI name with a
            # doubled path separator. Build it explicitly before installation.
            set(make_args /R MAKE=nmake build_libs "apps\\openssl.exe")
        else()
            find_package(Perl REQUIRED)
            find_program(OPENSSL_MAKE NAMES gmake make REQUIRED)
            list(APPEND configure_args -fPIC -fvisibility=hidden)
            set(make_args -j4)
        endif()
        ExternalProject_Add(online_openssl
            URL https://github.com/openssl/openssl/releases/download/openssl-4.1.1/openssl-4.1.1.tar.gz
            URL_HASH SHA256=cb6a1080edd2f71fd0cf785d57df479fe67998aa166151f407cb50e50db8fc62
            CONFIGURE_COMMAND "${PERL_EXECUTABLE}" <SOURCE_DIR>/Configure ${configure_args}
            BUILD_COMMAND "${OPENSSL_MAKE}" ${make_args} install_sw
            INSTALL_COMMAND ""
            BUILD_BYPRODUCTS "${prefix}/lib/libssl${CMAKE_STATIC_LIBRARY_SUFFIX}"
                               "${prefix}/lib/libcrypto${CMAKE_STATIC_LIBRARY_SUFFIX}")
    endif()

    add_library(OnlineTLS INTERFACE)
    if(TARGET online_openssl)
        add_dependencies(OnlineTLS online_openssl)
    endif()
    target_include_directories(OnlineTLS SYSTEM INTERFACE "${prefix}/include")
    target_link_libraries(OnlineTLS INTERFACE "${prefix}/lib/libssl${CMAKE_STATIC_LIBRARY_SUFFIX}"
                                               "${prefix}/lib/libcrypto${CMAKE_STATIC_LIBRARY_SUFFIX}")
    if(WIN32)
        target_link_libraries(OnlineTLS INTERFACE ws2_32 crypt32 advapi32 user32 bcrypt)
    else()
        target_link_libraries(OnlineTLS INTERFACE ${CMAKE_DL_LIBS})
        target_link_options(OnlineTLS INTERFACE "LINKER:--exclude-libs,libcrypto.a:libssl.a")
    endif()
endfunction()
bk2_online_tls()
