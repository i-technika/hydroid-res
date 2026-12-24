# In place of the source of an expat, with the names of its targets, its options as they are by
# default, and nothing to compile.
cmake_minimum_required(VERSION 3.24)
project(expat LANGUAGES C)

set(shared ON)
if(DEFINED BUILD_SHARED_LIBS)
  set(shared ${BUILD_SHARED_LIBS})
endif()
option(EXPAT_SHARED_LIBS "" ${shared})
set(type STATIC)
if(EXPAT_SHARED_LIBS)
  set(type SHARED)
endif()

file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/empty.c "")
add_library(expat ${type} ${CMAKE_CURRENT_BINARY_DIR}/empty.c)
add_library(expat::expat ALIAS expat)
add_library(expat-twin ${type} ${CMAKE_CURRENT_BINARY_DIR}/empty.c)
add_library(expat::twin ALIAS expat-twin)

foreach(option IN ITEMS EXPAT_BUILD_TOOLS EXPAT_BUILD_EXAMPLES EXPAT_BUILD_TESTS EXPAT_BUILD_DOCS
    EXPAT_BUILD_PKGCONFIG EXPAT_ENABLE_INSTALL)
  option(${option} "" ON)
  if(${option})
    set_property(GLOBAL APPEND PROPERTY parent_expat_made ${option})
  endif()
endforeach()
if(EXPAT_ENABLE_INSTALL)
  install(FILES CMakeLists.txt DESTINATION expat)
endif()
