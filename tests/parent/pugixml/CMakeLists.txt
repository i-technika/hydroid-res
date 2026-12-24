# In place of the source of a pugixml, with the names of its targets and options and nothing to
# compile. The version is that of pugixml 1.14, with which an option() goes over a plain variable.
cmake_minimum_required(VERSION 3.5...3.12)
project(pugixml LANGUAGES CXX)

option(BUILD_SHARED_LIBS "" OFF)
option(PUGIXML_BUILD_TESTS "" OFF)
# Before 1.15 there is no option for this.
install(FILES CMakeLists.txt DESTINATION pugixml)

file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/empty.cpp "")
add_library(pugixml-static ${CMAKE_CURRENT_BINARY_DIR}/empty.cpp)
add_library(pugixml::pugixml ALIAS pugixml-static)
add_library(pugixml-twin ${CMAKE_CURRENT_BINARY_DIR}/empty.cpp)
add_library(pugixml::twin ALIAS pugixml-twin)

if(PUGIXML_BUILD_TESTS)
  set_property(GLOBAL APPEND PROPERTY parent_pugixml_made PUGIXML_BUILD_TESTS)
endif()
