# Fails unless parent/, a project that has a pugixml and an expat of its own in each of the ways it
# can, keeps them as they are, with hydroid-res linking them, and cannot install a hydroid-res made
# with them (#434, #442). SOURCE is hydroid-res, DIR a folder of this test's own; Nested.cmake says
# the rest.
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
      -DBUILD_SHARED_LIBS=ON)

  execute_process(COMMAND ${CMAKE_COMMAND} -DHYDROID_RES_INSTALL=ON ${build}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
  if(result EQUAL 0 OR NOT out MATCHES "HYDROID_RES_INSTALL needs the")
    message(FATAL_ERROR "A parent with ${what} installs hydroid-res (${result}):\n${out}")
  endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
