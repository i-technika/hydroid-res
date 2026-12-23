# A project that has nothing of hydroid-res but an installed copy: no source, no build tree. The
# test Install.IsAllAConsumerNeeds and the jobs of packages.yml build it, and it shows how a project
# uses a package (README.md, "Using a package").
cmake_minimum_required(VERSION 3.24)
project(hydroid-res-consumer LANGUAGES C CXX)

set(HYDROID_RES_VERSION "" CACHE STRING "The version to ask for")
find_package(hydroid-res ${HYDROID_RES_VERSION} CONFIG REQUIRED COMPONENTS rc)

enable_testing()

# The res/ folder as a .hrt file, which the programs read.
file(GLOB_RECURSE res CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/*)
add_custom_command(OUTPUT app.hrt
  COMMAND hydroid::rc compile ${CMAKE_CURRENT_SOURCE_DIR}/res -o app.hrt com.example
  DEPENDS ${res} hydroid::rc
  VERBATIM)
add_custom_target(app-hrt DEPENDS app.hrt)

add_executable(consumer-cpp main.cpp)
target_compile_features(consumer-cpp PRIVATE cxx_std_17)
add_executable(consumer-c main.c)
foreach(program IN ITEMS consumer-cpp consumer-c)
  target_link_libraries(${program} PRIVATE hydroid::res)
  add_dependencies(${program} app-hrt)
  add_test(NAME ${program}
    COMMAND ${program} ${CMAKE_CURRENT_BINARY_DIR}/app.hrt)
  # Where a shared library is on Windows, which has no rpath.
  set_tests_properties(${program} PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:hydroid::res>")
endforeach()

# A shared library that holds a static hydroid-res, which links only where that is made for it, as the
# packages are.
option(CONSUMER_MODULE "Also link hydroid::res into a shared library" OFF)
if(CONSUMER_MODULE)
  add_library(consumer-module MODULE main.c)
  target_link_libraries(consumer-module PRIVATE hydroid::res)
endif()

# Each header compiles by itself, in C++17 and C++20, and on Windows after a <windows.h> with its
# min and max macros, as WinUI's own come.
get_target_property(include_dir hydroid::res INTERFACE_INCLUDE_DIRECTORIES)
file(GLOB_RECURSE headers RELATIVE ${include_dir}
  ${include_dir}/hydroid/*.h ${include_dir}/hydroid_res*.h)
list(LENGTH headers count)
if(count LESS 10)
  message(FATAL_ERROR "Only these headers in ${include_dir}: ${headers}")
endif()
set(sources "")
foreach(header IN LISTS headers)
  string(MAKE_C_IDENTIFIER "${header}" name)
  set(source ${CMAKE_CURRENT_BINARY_DIR}/headers/${name}.cpp)
  file(CONFIGURE OUTPUT ${source} @ONLY CONTENT [[
#if defined(_WIN32)
#include <windows.h>
#endif
#include "@header@"
#include "@header@"
]])
  list(APPEND sources ${source})
endforeach()
foreach(standard IN ITEMS 17 20)
  add_library(headers-${standard} OBJECT ${sources})
  set_target_properties(headers-${standard} PROPERTIES
    CXX_STANDARD ${standard} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  target_link_libraries(headers-${standard} PRIVATE hydroid::res)
endforeach()
