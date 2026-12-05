cmake_minimum_required(VERSION 3.31.0)
project(wodds-web VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenDDS REQUIRED)
find_package(Threads REQUIRED)

# ------------------------------------------------------------------
# Server Executable
# ------------------------------------------------------------------
set(CIVETWEB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/civetweb)
add_executable(wodds-server
    ${CMAKE_CURRENT_SOURCE_DIR}/src/server.cpp
    ${CIVETWEB_DIR}/civetweb.c
)
target_compile_definitions(wodds-server PRIVATE USE_WEBSOCKET NO_SSL)
target_include_directories(wodds-server PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ------------------------------------------------------------------
# OpenDDS
# ------------------------------------------------------------------
file(GLOB IDL_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/idl/*.idl)
opendds_target_sources(wodds-server PUBLIC ${IDL_FILES} OPENDDS_IDL_OPTIONS -Gxtypes-complete -Lc++11)
target_link_libraries(wodds-server PRIVATE
  Threads::Threads
  OpenDDS::Dcps
  OpenDDS::Tcp
  OpenDDS::Udp
  OpenDDS::Multicast
  OpenDDS::Rtps_Udp
  OpenDDS::InfoRepoDiscovery
)

# ------------------------------------------------------------------
# Auto Generating Script
# ------------------------------------------------------------------
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(GENERATED_HEADER ${CMAKE_CURRENT_SOURCE_DIR}/src/generated.hpp)
add_custom_command(
    OUTPUT ${GENERATED_HEADER}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/generate.py ${CMAKE_CURRENT_SOURCE_DIR}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/generate.py ${IDL_FILES}
    COMMENT "Generating header from IDL files"
    VERBATIM
)
add_custom_target(
    generate_script ALL
    DEPENDS ${GENERATED_HEADER}
)
add_dependencies(wodds-server generate_script)
