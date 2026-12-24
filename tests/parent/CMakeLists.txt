# A project that adds the source of hydroid-res, and has a pugixml and an expat of its own or leaves
# them to hydroid-res, as PUGIXML and EXPAT say:
#   subdirectory  it made them before, with add_subdirectory
#   declare       it has a FetchContent_Declare of them alone
#   clone         the same, of a git repository that has them in a folder, as expat's
#   package       it found them with find_package
#   none          hydroid-res gets them
# CheckParent.cmake and CheckParentInstall.cmake only configure it, so nothing here can be compiled.
cmake_minimum_required(VERSION 3.24)
project(hydroid-res-parent LANGUAGES C CXX)

set(deps "")
foreach(dep IN ITEMS pugixml expat)
  string(TOUPPER ${dep} upper)
  set(how "${${upper}}")
  set(source ${CMAKE_CURRENT_SOURCE_DIR}/${dep})
  if(how STREQUAL "subdirectory")
    add_subdirectory(${dep})
  elseif(how STREQUAL "declare")
    include(FetchContent)
    FetchContent_Declare(${dep} SOURCE_DIR ${source})
  elseif(how STREQUAL "clone")
    include(FetchContent)
    set(FETCHCONTENT_SOURCE_DIR_${upper} ${CMAKE_CURRENT_SOURCE_DIR}) # In place of a download.
    FetchContent_Declare(${dep}
      GIT_REPOSITORY https://example.com/${dep}.git
      GIT_TAG        main
      SOURCE_SUBDIR  ${dep})
  elseif(how STREQUAL "package")
    find_package(${dep} CONFIG REQUIRED PATHS ${CMAKE_CURRENT_SOURCE_DIR}/packages NO_DEFAULT_PATH)
  elseif(how STREQUAL "none")
    set(FETCHCONTENT_SOURCE_DIR_${upper} ${source})
    continue()
  else()
    message(FATAL_ERROR "${dep} is '${how}'")
  endif()
  list(APPEND deps ${dep})
endforeach()

# As any project may, before it adds others.
include(GNUInstallDirs)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/LICENSE "The parent's\n")
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR})

add_subdirectory(${HYDROID_RES_SOURCE} hydroid-res)

# What a package has, by the same names (#451).
if(NOT TARGET hydroid::res OR (HYDROID_RES_BUILD_TOOLS AND NOT TARGET hydroid::rc))
  message(FATAL_ERROR "The source of hydroid-res makes no hydroid::res or no hydroid::rc")
endif()

# Its own are as they were, like the twin that each made next to it, and hydroid-res links them.
get_target_property(links hydroid-res LINK_LIBRARIES)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/made.txt "")
foreach(dep IN LISTS deps)
  foreach(property IN ITEMS COMPILE_DEFINITIONS INTERFACE_COMPILE_DEFINITIONS
      C_VISIBILITY_PRESET CXX_VISIBILITY_PRESET VISIBILITY_INLINES_HIDDEN
      POSITION_INDEPENDENT_CODE)
    get_property(value TARGET ${dep}::${dep} PROPERTY ${property})
    get_property(expected TARGET ${dep}::twin PROPERTY ${property})
    if(NOT "${value}" STREQUAL "${expected}")
      message(FATAL_ERROR "hydroid-res gave the ${dep} of its parent ${property}=${value}")
    endif()
  endforeach()
  get_target_property(type ${dep}::${dep} TYPE)
  if(BUILD_SHARED_LIBS AND NOT type STREQUAL "SHARED_LIBRARY")
    message(FATAL_ERROR "hydroid-res made the ${dep} of its parent a ${type}")
  endif()
  # For CheckParent.cmake: what each is, whether a static one links into a shared library, and which
  # of its options were on.
  get_property(made GLOBAL PROPERTY parent_${dep}_made)
  get_property(pic TARGET ${dep}::${dep} PROPERTY POSITION_INDEPENDENT_CODE)
  if(pic AND type STREQUAL "STATIC_LIBRARY")
    list(PREPEND made PIC)
  endif()
  file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/made.txt "${dep} ${type} ${made}\n")
  if(NOT "${dep}::${dep}" IN_LIST links)
    message(FATAL_ERROR "hydroid-res links ${links}, not the ${dep} of its parent")
  endif()
endforeach()

# The files of hydroid-res that cmake --install copies.
set(files "$<TARGET_FILE:hydroid-res>\n$<TARGET_LINKER_FILE:hydroid-res>\n")
get_target_property(type hydroid-res TYPE)
if(type STREQUAL "SHARED_LIBRARY" AND NOT WIN32)
  string(APPEND files "$<TARGET_SONAME_FILE:hydroid-res>\n")
endif()
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/files-$<CONFIG>.txt CONTENT "${files}")
