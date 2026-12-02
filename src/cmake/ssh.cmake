# ssh.cmake - libssh and its crypto library Mbed TLS, for the ssh server (src/net).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Why these two: src/docs/ssh-server.md. Both are submodules, built as projects of their own in
# the build folder, so their options and their find_package calls stay out of sintranx's, and
# nothing is installed on the machine. Gives the target sx_libssh.

include(ExternalProject)
find_package(Threads REQUIRED)

foreach(part libssh/CMakeLists.txt mbedtls/CMakeLists.txt mbedtls/framework/CMakeLists.txt)
    if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/external/${part})
        message(FATAL_ERROR "src/external/${part} is missing: run `make submodules`, "
                            "or configure with -DSX_SSH=OFF for a sintranx without the ssh server.")
    endif()
endforeach()

set(SX_SSH_PREFIX ${CMAKE_BINARY_DIR}/ssh-libs)
set(SX_SSH_COMMON
    -DCMAKE_BUILD_TYPE=RelWithDebInfo
    -DCMAKE_INSTALL_PREFIX=${SX_SSH_PREFIX}
    -DCMAKE_INSTALL_LIBDIR=lib
    -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON)
if(CMAKE_TOOLCHAIN_FILE)
    list(APPEND SX_SSH_COMMON -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE})
endif()

# Every connection has a thread of its own, so Mbed TLS needs its locks (libssh README.mbedtls:
# without them ssh_init fails). cmake/mbedtls_threads.h is added to Mbed TLS's own settings.
ExternalProject_Add(sx_mbedtls_build
    SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/mbedtls
    BINARY_DIR ${CMAKE_BINARY_DIR}/mbedtls-build
    CMAKE_ARGS ${SX_SSH_COMMON} -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF -DGEN_FILES=OFF
               -DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DUSE_STATIC_MBEDTLS_LIBRARY=ON
               -DMBEDTLS_FATAL_WARNINGS=OFF
               -DMBEDTLS_USER_CONFIG_FILE=${CMAKE_CURRENT_SOURCE_DIR}/cmake/mbedtls_threads.h
    DOWNLOAD_COMMAND "" UPDATE_COMMAND ""
    BUILD_BYPRODUCTS ${SX_SSH_PREFIX}/lib/libmbedtls.a ${SX_SSH_PREFIX}/lib/libmbedx509.a
                     ${SX_SSH_PREFIX}/lib/libmbedcrypto.a)

# Only what the server uses: no sftp, no Kerberos, no compression, no commands run by libssh.
ExternalProject_Add(sx_libssh_build
    DEPENDS sx_mbedtls_build
    SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/libssh
    BINARY_DIR ${CMAKE_BINARY_DIR}/libssh-build
    CMAKE_ARGS ${SX_SSH_COMMON} -DCMAKE_PREFIX_PATH=${SX_SSH_PREFIX}
               -DMBEDTLS_ROOT_DIR=${SX_SSH_PREFIX}
               "-DCMAKE_C_FLAGS=-DMBEDTLS_USER_CONFIG_FILE=\\\"${CMAKE_CURRENT_SOURCE_DIR}/cmake/mbedtls_threads.h\\\""
               -DWITH_MBEDTLS=ON -DWITH_SERVER=ON -DBUILD_SHARED_LIBS=OFF -DWITH_SFTP=OFF
               -DWITH_GSSAPI=OFF -DWITH_ZLIB=OFF -DWITH_NACL=OFF -DWITH_EXEC=OFF -DWITH_PCAP=OFF
               -DWITH_GEX=OFF -DWITH_EXAMPLES=OFF -DWITH_FIDO2=OFF -DWITH_SYMBOL_VERSIONING=OFF
               -DWITH_DEBUG_CALLTRACE=OFF
    DOWNLOAD_COMMAND "" UPDATE_COMMAND ""
    BUILD_BYPRODUCTS ${SX_SSH_PREFIX}/lib/libssh.a)

file(MAKE_DIRECTORY ${SX_SSH_PREFIX}/include)
add_library(sx_libssh INTERFACE)
add_dependencies(sx_libssh sx_libssh_build)
target_include_directories(sx_libssh SYSTEM INTERFACE ${SX_SSH_PREFIX}/include)
target_compile_definitions(sx_libssh INTERFACE LIBSSH_STATIC)
target_link_libraries(sx_libssh INTERFACE ${SX_SSH_PREFIX}/lib/libssh.a
    ${SX_SSH_PREFIX}/lib/libmbedtls.a ${SX_SSH_PREFIX}/lib/libmbedx509.a
    ${SX_SSH_PREFIX}/lib/libmbedcrypto.a Threads::Threads)
if(PLATFORM_WINDOWS)
    target_link_libraries(sx_libssh INTERFACE ws2_32 iphlpapi bcrypt)
endif()
