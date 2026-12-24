# In place of the source of an expat, with the names of its targets and nothing to compile.
cmake_minimum_required(VERSION 3.24)
project(expat LANGUAGES C)

file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/empty.c "")
add_library(expat ${CMAKE_CURRENT_BINARY_DIR}/empty.c)
add_library(expat::expat ALIAS expat)
add_library(expat-twin ${CMAKE_CURRENT_BINARY_DIR}/empty.c)
add_library(expat::twin ALIAS expat-twin)

# What hydroid-res sets for the one it makes itself.
foreach(option IN ITEMS EXPAT_SHARED_LIBS EXPAT_ENABLE_INSTALL CMAKE_POLICY_DEFAULT_CMP0077)
  if(DEFINED ${option})
    set_property(GLOBAL APPEND PROPERTY parent_expat_options ${option})
  endif()
endforeach()
