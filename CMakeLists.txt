# SPDX-License-Identifier: AGPL-3.0-or-later

cmake_minimum_required(VERSION 3.20...4.3.2)
project(dokster VERSION 0.2.0)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(FetchContent)

# md4c (static, not installed)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  md4c
  GIT_REPOSITORY https://github.com/mity/md4c.git
  GIT_TAG release-0.5.2
)
FetchContent_MakeAvailable(md4c)
set_property(TARGET md4c md4c-html PROPERTY EXCLUDE_FROM_ALL TRUE)

# uSockets
FetchContent_Declare(
  usockets
  GIT_REPOSITORY https://github.com/uNetworking/uSockets.git
  GIT_TAG v0.8.8
)
FetchContent_MakeAvailable(usockets)

# uWebSockets (Header-only)
FetchContent_Declare(
  uwebsockets
  GIT_REPOSITORY https://github.com/uNetworking/uWebSockets.git
  GIT_TAG v20.70.0
)
FetchContent_MakeAvailable(uwebsockets)

# uSockets sources (minimal non-SSL build for Linux)
set(USOCKETS_SOURCES
    ${usockets_SOURCE_DIR}/src/bsd.c
    ${usockets_SOURCE_DIR}/src/context.c
    ${usockets_SOURCE_DIR}/src/loop.c
    ${usockets_SOURCE_DIR}/src/socket.c
    ${usockets_SOURCE_DIR}/src/udp.c
    ${usockets_SOURCE_DIR}/src/eventing/epoll_kqueue.c
)

set(DOKSTER_SOURCES
    src/main.cpp
    src/renderer.cpp
    ${USOCKETS_SOURCES}
)

add_executable(dokster ${DOKSTER_SOURCES})
target_link_libraries(dokster PRIVATE md4c md4c-html)
target_include_directories(dokster PRIVATE
    ${uwebsockets_SOURCE_DIR}/src
    ${usockets_SOURCE_DIR}/src
)
target_compile_definitions(dokster PRIVATE UWS_NO_ZLIB LIBUS_NO_SSL)

# NOTE: The install() rules below are broken when combined with
# FetchContent(md4c) — md4c 0.5.2 auto-generates a .pc install rule
# that references a path that never exists, aborting the whole install.
# Use ./install.sh instead. These rules are kept for future use once
# md4c (or our FetchContent strategy) is fixed.
install(TARGETS dokster RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES man/dokster.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1 OPTIONAL)

# Benchmarks
add_executable(bench_renderer tests/bench_renderer.cpp src/renderer.cpp)
target_link_libraries(bench_renderer PRIVATE md4c md4c-html)
target_include_directories(bench_renderer PRIVATE src)

# Tests
enable_testing()

add_executable(test_renderer tests/test_renderer.cpp src/renderer.cpp)
target_link_libraries(test_renderer PRIVATE md4c md4c-html)
target_include_directories(test_renderer PRIVATE src)
add_test(NAME test_renderer COMMAND test_renderer)

add_executable(test_config tests/test_config.cpp)
target_include_directories(test_config PRIVATE src)
add_test(NAME test_config COMMAND test_config)

add_executable(test_path_utils tests/test_path_utils.cpp)
target_include_directories(test_path_utils PRIVATE src)
add_test(NAME test_path_utils COMMAND test_path_utils)
