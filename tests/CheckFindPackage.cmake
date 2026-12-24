# Installs the build tree BUILD, and fails unless find_package takes of that the components it should
# (#441). CONFIG is the configuration, DIR a folder of this test's own; Nested.cmake says the rest.
include(${CMAKE_CURRENT_LIST_DIR}/Nested.cmake)

# Configures finder/, which fails unless each request is answered as it says, with ARGN.
function(find requests)
  file(REMOVE_RECURSE ${DIR}/build)
  run("Asking for hydroid-res"
    ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_LIST_DIR}/finder -B ${DIR}/build ${generator}
      -Dhydroid-res_ROOT=${DIR}/prefix "-DREQUESTS=${requests}" ${ARGN})
  set(output "${output}" PARENT_SCOPE)
endfunction()

file(REMOVE_RECURSE ${DIR})
run("cmake --install"
  ${CMAKE_COMMAND} --install ${BUILD} --config "${CONFIG}" --prefix ${DIR}/prefix)
file(GLOB_RECURSE package ${DIR}/prefix/hydroid-res-config.cmake)
get_filename_component(package ${package} DIRECTORY)

find("1 COMPONENTS rc|1 COMPONENTS res rc|1 COMPONENTS res OPTIONAL_COMPONENTS nothere\
|0 COMPONENTS nothere|0 COMPONENTS rc nothere")
file(REMOVE ${package}/hydroid-rc-targets.cmake)
find("1|1 COMPONENTS res|1 OPTIONAL_COMPONENTS rc|0 COMPONENTS rc|0 COMPONENTS res rc")
if(NOT output MATCHES "hydroid-rc is not installed")
  message(FATAL_ERROR "find_package does not say that hydroid-rc is missing:\n${output}")
endif()
file(REMOVE_RECURSE ${DIR})
