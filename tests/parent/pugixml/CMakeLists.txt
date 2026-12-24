# In place of the source of a pugixml, with the names of its targets and nothing to compile.
cmake_minimum_required(VERSION 3.24)
project(pugixml LANGUAGES CXX)

file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/empty.cpp "")
add_library(pugixml-static ${CMAKE_CURRENT_BINARY_DIR}/empty.cpp)
add_library(pugixml::pugixml ALIAS pugixml-static)
add_library(pugixml-twin ${CMAKE_CURRENT_BINARY_DIR}/empty.cpp)
add_library(pugixml::twin ALIAS pugixml-twin)

# What hydroid-res sets for the one it makes itself.
foreach(option IN ITEMS PUGIXML_NO_EXCEPTIONS PUGIXML_BUILD_TESTS CMAKE_POLICY_DEFAULT_CMP0077)
  if(DEFINED ${option})
    set_property(GLOBAL APPEND PROPERTY parent_pugixml_options ${option})
  endif()
endforeach()
