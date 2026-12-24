# Asks for the hydroid-res in hydroid-res_ROOT as each of REQUESTS, separated by "|", says: whether
# it is to be found, 1 or 0, and the arguments of find_package. Then WITH are the targets there are,
# separated so too, and WITHOUT one there is not. OWN is res, rc or both, separated so: the targets
# hydroid:: that the project has already, as one with the source of hydroid-res.
# CheckFindPackage.cmake and CheckParentInstall.cmake configure it, for which it needs no compiler.
cmake_minimum_required(VERSION 3.24)
project(hydroid-res-finder LANGUAGES NONE)

# The machine's own packages do not count.
set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH OFF)
set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF)
set(CMAKE_FIND_USE_PACKAGE_REGISTRY OFF)
set(CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY OFF)

# An ALIAS, as that of the source is.
string(REPLACE "|" ";" own "${OWN}")
if("res" IN_LIST own)
  add_library(own-res INTERFACE)
  add_library(hydroid::res ALIAS own-res)
endif()
if("rc" IN_LIST own)
  add_executable(own-rc IMPORTED GLOBAL)
  add_executable(hydroid::rc ALIAS own-rc)
endif()

string(REPLACE "|" ";" requests "${REQUESTS}")
set(count 0)
foreach(request IN LISTS requests)
  math(EXPR count "${count} + 1")
  # A folder each, as the targets of a package are of the folder that found it.
  add_subdirectory(request request-${count})
endforeach()
