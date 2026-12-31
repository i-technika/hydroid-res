# A project that has nothing of hydroid-res but an installed copy: no source, no build tree. The
# test Install.IsAllAConsumerNeeds and the jobs of packages.yml build it, and it shows how a project
# uses a package (README.md, "Using a package").
cmake_minimum_required(VERSION 3.24)
project(hydroid-res-consumer LANGUAGES C CXX)

set(HYDROID_RES_VERSION "" CACHE STRING "The version to ask for")
find_package(hydroid-res ${HYDROID_RES_VERSION} CONFIG REQUIRED COMPONENTS rc)

enable_testing()

# The res/ folder as a .hrt file, which the programs read. It is made again when a file there changes,
# and, by the list in res.txt, when one is added or removed.
file(GLOB_RECURSE res CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/*)
file(CONFIGURE OUTPUT res.txt CONTENT "${res}")
add_custom_command(OUTPUT app.hrt
  COMMAND hydroid::rc compile ${CMAKE_CURRENT_SOURCE_DIR}/res -o app.hrt com.example
  DEPENDS ${res} ${CMAKE_CURRENT_BINARY_DIR}/res.txt hydroid::rc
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

# The same for a res/ folder that names resources of the framework: it is compiled with the
# framework.hrt of a release, unpacked, which is loaded before it (README.md, "Using a package").
set(CONSUMER_FRAMEWORK "" CACHE PATH "The unpacked framework.zip of the consumer-framework program")
if(CONSUMER_FRAMEWORK)
  set(themes ${CMAKE_CURRENT_SOURCE_DIR}/framework-res/values/themes.xml)
  add_custom_command(OUTPUT themed.hrt
    COMMAND hydroid::rc compile ${CMAKE_CURRENT_SOURCE_DIR}/framework-res -o themed.hrt
      --framework ${CONSUMER_FRAMEWORK}/framework.hrt com.example
    DEPENDS ${themes} ${CONSUMER_FRAMEWORK}/framework.hrt hydroid::rc
    VERBATIM)
  add_custom_target(themed-hrt DEPENDS themed.hrt)
  add_executable(consumer-framework framework.c)
  target_link_libraries(consumer-framework PRIVATE hydroid::res)
  add_dependencies(consumer-framework themed-hrt)
  add_test(NAME consumer-framework
    COMMAND consumer-framework ${CONSUMER_FRAMEWORK} ${CMAKE_CURRENT_BINARY_DIR}/themed.hrt)
  set_tests_properties(consumer-framework PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:hydroid::res>")
endif()

# A shared library that holds a static hydroid-res, which links only where that is made for it, as the
# packages are.
option(CONSUMER_MODULE "Also link hydroid::res into a shared library" OFF)
if(CONSUMER_MODULE)
  add_library(consumer-module MODULE main.c)
  target_link_libraries(consumer-module PRIVATE hydroid::res)
endif()

# A program and a shared library that it links, which both use hydroid-res: with a shared one there
# is one of it in the program, and each reads the tables that the other makes (#474).
get_target_property(type hydroid::res TYPE)
if(type STREQUAL "SHARED_LIBRARY")
  add_library(consumer-view SHARED view.cpp)
  add_executable(consumer-app app.cpp)
  target_link_libraries(consumer-app PRIVATE consumer-view)
  foreach(target IN ITEMS consumer-view consumer-app)
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_link_libraries(${target} PRIVATE hydroid::res)
  endforeach()
  add_dependencies(consumer-app app-hrt)
  add_test(NAME consumer-app COMMAND consumer-app ${CMAKE_CURRENT_BINARY_DIR}/app.hrt)
  set_tests_properties(consumer-app PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:hydroid::res>")
endif()

# Programs with a pugixml and an expat of their own, whose sources these two are, of other versions
# than hydroid-res has inside and in modes that change their API: linked before hydroid::res, after
# it, and with every object file of each static library (#434).
set(CONSUMER_PUGIXML "" CACHE PATH "The source of the pugixml of the consumer-own-xml programs")
set(CONSUMER_EXPAT "" CACHE PATH "The source of the expat of the consumer-own-xml programs")
if(CONSUMER_PUGIXML AND CONSUMER_EXPAT)
  add_library(own-pugixml STATIC ${CONSUMER_PUGIXML}/src/pugixml.cpp)
  target_include_directories(own-pugixml PUBLIC ${CONSUMER_PUGIXML}/src)
  target_compile_definitions(own-pugixml PUBLIC PUGIXML_WCHAR_MODE)
  # Compiled here, as the checks of expat's own CMakeLists.txt take longer than its three files.
  add_library(own-expat STATIC ${CONSUMER_EXPAT}/lib/xmlparse.c ${CONSUMER_EXPAT}/lib/xmlrole.c
    ${CONSUMER_EXPAT}/lib/xmltok.c)
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/own-expat/expat_config.h "")
  target_include_directories(own-expat
    PUBLIC ${CONSUMER_EXPAT}/lib
    PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/own-expat)
  target_compile_definitions(own-expat
    PUBLIC XML_STATIC XML_UNICODE
    PRIVATE BYTEORDER=1234 XML_CONTEXT_BYTES=1024 XML_DTD XML_GE=1 XML_NS XML_POOR_ENTROPY)

  set(own_xml_before own-pugixml own-expat hydroid::res)
  set(own_xml_after hydroid::res own-pugixml own-expat)
  set(own_xml_programs before after)
  get_target_property(type hydroid::res TYPE)
  if(type STREQUAL "STATIC_LIBRARY")
    set(own_xml_whole "$<LINK_LIBRARY:WHOLE_ARCHIVE,own-pugixml,own-expat,hydroid::res>")
    list(APPEND own_xml_programs whole)
  endif()
  foreach(order IN LISTS own_xml_programs)
    set(program consumer-own-xml-${order})
    add_executable(${program} own_xml.cpp)
    target_compile_features(${program} PRIVATE cxx_std_17)
    target_link_libraries(${program} PRIVATE ${own_xml_${order}})
    add_test(NAME ${program} COMMAND ${program} ${CMAKE_CURRENT_SOURCE_DIR}/res)
    set_tests_properties(${program} PROPERTIES
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:hydroid::res>")
  endforeach()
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
