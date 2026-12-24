# Fails unless a hydroid-res to be installed is made position-independent and, with MSVC, under a
# name of its own in Debug (#438), but not where its options say otherwise or it is not to be
# installed; and unless one for 32-bit Linux, and no other, is compiled for inode numbers of 64 bits
# (#450), and what links it is not. SOURCE is hydroid-res, DIR a folder of this test's own;
# Nested.cmake says the rest. The pugixml and expat are those of parent/, as they are quick to
# configure.
#
# CMake also includes this after project() of hydroid-res, with EXPECTED and EXPECTED_MSVC of
# `configure` below, and check_defaults then runs when all of hydroid-res is configured. With
# POINTER_SIZE it is as if the compiler made programs of that, since few have the headers for it.

if(NOT CMAKE_SCRIPT_MODE_FILE)
  if(POINTER_SIZE)
    set(CMAKE_SIZEOF_VOID_P ${POINTER_SIZE})
  endif()
  function(check_defaults)
    foreach(property IN ITEMS POSITION_INDEPENDENT_CODE DEBUG_POSTFIX)
      get_target_property(value hydroid-res ${property})
      if("${value}" STREQUAL "value-NOTFOUND")
        set(value none)
      endif()
      list(APPEND values ${value})
    endforeach()
    string(JOIN " " values ${values})
    set(expected "${EXPECTED}")
    if(MSVC)
      set(expected "${EXPECTED_MSVC}")
    endif()
    if(NOT values STREQUAL expected)
      message(FATAL_ERROR "hydroid-res is '${values}', not '${expected}'")
    endif()
    set(expected "")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SIZEOF_VOID_P EQUAL 4)
      set(expected "-U_FILE_OFFSET_BITS -D_FILE_OFFSET_BITS=64")
    endif()
    get_target_property(options hydroid-res COMPILE_OPTIONS)
    string(REGEX MATCHALL "-[UD]_FILE_OFFSET_BITS[^;]*" options "${options}")
    get_target_property(interface hydroid-res INTERFACE_COMPILE_OPTIONS)
    if(NOT options STREQUAL expected OR interface MATCHES "_FILE_OFFSET_BITS")
      message(FATAL_ERROR "hydroid-res of ${CMAKE_SIZEOF_VOID_P}-byte pointers is compiled with "
        "'${options}', not '${expected}', and what links it with '${interface}'")
    endif()
  endfunction()
  cmake_language(DEFER CALL check_defaults)
  return()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/Nested.cmake)

# One build folder for all, so that the compilers are looked at once.
function(configure what expected expected_msvc)
  run("Configuring hydroid-res ${what}"
    ${CMAKE_COMMAND} -S ${SOURCE} -B ${DIR} ${generator} -C ${CACHE}
      -DHYDROID_RES_BUILD_TESTS=OFF -DHYDROID_RES_BUILD_TOOLS=OFF -DBUILD_SHARED_LIBS=OFF
      # Without which the target has no DEBUG_POSTFIX of CMAKE_DEBUG_POSTFIX.
      -DCMAKE_BUILD_TYPE=Debug
      -DFETCHCONTENT_SOURCE_DIR_PUGIXML=${CMAKE_CURRENT_LIST_DIR}/parent/pugixml
      -DFETCHCONTENT_SOURCE_DIR_EXPAT=${CMAKE_CURRENT_LIST_DIR}/parent/expat
      -DCMAKE_PROJECT_hydroid-res_INCLUDE=${CMAKE_CURRENT_LIST_FILE}
      "-DEXPECTED=${expected}" "-DEXPECTED_MSVC=${expected_msvc}" ${ARGN})
endfunction()

file(REMOVE_RECURSE ${DIR})
configure("with no option" "ON none" "ON d")
configure("not to be installed" "none none" "none none" -DHYDROID_RES_INSTALL=OFF)
configure("with options" "OFF _dbg" "OFF _dbg" -DHYDROID_RES_INSTALL=ON
  -DCMAKE_POSITION_INDEPENDENT_CODE=OFF -DCMAKE_DEBUG_POSTFIX=_dbg)
foreach(size IN ITEMS 4 8)
  configure("of ${size}-byte pointers" "OFF _dbg" "OFF _dbg" -DPOINTER_SIZE=${size})
endforeach()
file(REMOVE_RECURSE ${DIR})
