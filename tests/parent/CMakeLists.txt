# Projects that add the source of hydroid-res, for the tests CMake.ParentKeepsItsLibraries and
# CMake.ParentDeclaresExpatFromGit, which only configure them.
cmake_minimum_required(VERSION 3.24)
project(hydroid-res-parent LANGUAGES C CXX)

set(EXPAT "" CACHE PATH "The source of the expat to declare; empty to make a pugixml and an expat")

if(EXPAT)
  # What a clone of the repository is like, without the download: expat is in a folder of it.
  include(FetchContent)
  set(clone ${CMAKE_CURRENT_BINARY_DIR}/expat-clone)
  file(COPY ${EXPAT}/ DESTINATION ${clone}/expat)
  set(FETCHCONTENT_SOURCE_DIR_EXPAT ${clone} CACHE PATH "")
  FetchContent_Declare(expat
    GIT_REPOSITORY https://github.com/libexpat/libexpat.git
    GIT_TAG        R_2_7_1
    SOURCE_SUBDIR  expat)
  add_subdirectory(${HYDROID_RES_SOURCE} hydroid-res)

  get_target_property(source expat SOURCE_DIR)
  get_target_property(definitions expat INTERFACE_COMPILE_DEFINITIONS)
  if(NOT source STREQUAL "${clone}/expat")
    message(FATAL_ERROR "The expat of ${source} was added, not the one declared")
  endif()
  if(NOT "XML_Parse=hydroid_res_XML_Parse" IN_LIST definitions)
    message(FATAL_ERROR "The expat declared has only these definitions: ${definitions}")
  endif()
  return()
endif()

# Made before hydroid-res is added, which keeps them as they are. Never built, so the two have
# nothing in them.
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
