# Fails unless parent/, a project that has a pugixml and an expat of its own in each of the ways it
# can, keeps them as they are, with hydroid-res linking them, and cannot install a hydroid-res made
# with them (#434, #442). One that it only declared is made with the options that the parent set, and
# otherwise as hydroid-res makes its own. The parent has hydroid::rc too, where it asks for the tool
# (#451). SOURCE is hydroid-res, DIR a folder of this test's own; Nested.cmake says the rest.
include(${CMAKE_CURRENT_LIST_DIR}/Nested.cmake)

file(REMOVE_RECURSE ${DIR})
# Each of the two in each way once.
foreach(ways IN ITEMS "subdirectory declare" "declare package" "package clone"
    "clone subdirectory" "none declare" "declare none")
  separate_arguments(ways)
  list(GET ways 0 pugixml)
  list(GET ways 1 expat)
  set(what "pugixml by ${pugixml} and expat by ${expat}")
  set(build ${DIR}/${pugixml}-${expat})
  # Shared, to see that the parent's become what it asked for, not what hydroid-res makes of its own.
  run("A parent with ${what}"
    ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_LIST_DIR}/parent -B ${build} ${generator} -C ${CACHE}
      -DHYDROID_RES_SOURCE=${SOURCE} -DPUGIXML=${pugixml} -DEXPAT=${expat}
      -DBUILD_SHARED_LIBS=ON -DHYDROID_RES_BUILD_TOOLS=ON)

  execute_process(COMMAND ${CMAKE_COMMAND} -DHYDROID_RES_INSTALL=ON ${build}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
  if(result EQUAL 0 OR NOT out MATCHES "HYDROID_RES_INSTALL needs the")
    message(FATAL_ERROR "A parent with ${what} installs hydroid-res (${result}):\n${out}")
  endif()
endforeach()

# Fails unless the two, only declared by a parent that sets the options ARGN, are made as `made`
# says and install the files `installed`, next to the parent's LICENSE.
function(declare name made installed)
  set(build ${DIR}/${name})
  run("A parent with ${name}"
    ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_LIST_DIR}/parent -B ${build} ${generator} -C ${CACHE}
      -DHYDROID_RES_SOURCE=${SOURCE} -DPUGIXML=declare -DEXPAT=clone ${ARGN})
  file(READ ${build}/made.txt is)
  if(NOT is STREQUAL made)
    message(FATAL_ERROR "With ${name}, not\n${made}but\n${is}")
  endif()
  run("Installing a parent with ${name}"
    ${CMAKE_COMMAND} --install ${build} --config Release --prefix ${build}/prefix)
  file(GLOB files RELATIVE ${build}/prefix ${build}/prefix/expat/* ${build}/prefix/pugixml/*)
  if(NOT files STREQUAL installed)
    message(FATAL_ERROR "With ${name}, not '${installed}' but '${files}' are installed")
  endif()
endfunction()

declare(no-options "pugixml STATIC_LIBRARY PIC\nexpat STATIC_LIBRARY PIC\n" "")
declare(own-options
  "pugixml STATIC_LIBRARY PUGIXML_BUILD_TESTS\nexpat SHARED_LIBRARY \
EXPAT_BUILD_TESTS;EXPAT_ENABLE_INSTALL\n"
  "expat/CMakeLists.txt;pugixml/CMakeLists.txt"
  -DPUGIXML_BUILD_TESTS=ON -DPUGIXML_INSTALL=ON -DEXPAT_SHARED_LIBS=ON -DEXPAT_BUILD_TESTS=ON
  -DEXPAT_ENABLE_INSTALL=ON -DCMAKE_POSITION_INDEPENDENT_CODE=OFF)
file(REMOVE_RECURSE ${DIR})
