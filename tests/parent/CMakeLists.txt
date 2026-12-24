# A project that made its own pugixml and expat before it adds the source of hydroid-res. The test
# CMake.ParentKeepsItsLibraries only configures it, so the two have nothing in them.
cmake_minimum_required(VERSION 3.24)
project(hydroid-res-parent LANGUAGES C CXX)

foreach(dep IN ITEMS pugixml expat)
  add_library(${dep} INTERFACE)
  add_library(${dep}::${dep} ALIAS ${dep})
endforeach()

add_subdirectory(${HYDROID_RES_SOURCE} hydroid-res)

get_target_property(links hydroid-res LINK_LIBRARIES)
foreach(dep IN ITEMS pugixml expat)
  get_target_property(definitions ${dep} INTERFACE_COMPILE_DEFINITIONS)
  if(definitions)
    message(FATAL_ERROR "hydroid-res gave the ${dep} of its parent ${definitions}")
  endif()
  if(NOT "${dep}::${dep}" IN_LIST links)
    message(FATAL_ERROR "hydroid-res links ${links}, not the ${dep} of its parent")
  endif()
endforeach()
