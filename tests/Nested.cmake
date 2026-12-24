# For the scripts of tests/CMakeLists.txt that configure another project, with what this one is made
# with: GENERATOR, PLATFORM, TOOLSET, and for one with languages CACHE, a file of the compilers and
# flags. Where they install this one, CONFIG is its configuration.

set(generator -G ${GENERATOR})
if(PLATFORM)
  list(APPEND generator -A ${PLATFORM})
endif()
if(TOOLSET)
  list(APPEND generator -T ${TOOLSET})
endif()

# For cmake --install and --build, which refuse an empty one: that of a build with no
# CMAKE_BUILD_TYPE (#459). And for ctest, which refuses one in CMake 4.5 (#460).
set(install_config "")
set(test_config "")
if(NOT "${CONFIG}" STREQUAL "")
  set(install_config --config ${CONFIG})
  set(test_config -C ${CONFIG})
endif()

# Runs a command, which must succeed, and leaves what it printed in `output`.
function(run what)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${what} failed (${result}):\n${out}")
  endif()
  set(output "${out}" PARENT_SCOPE)
endfunction()
