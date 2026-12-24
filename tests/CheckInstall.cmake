# Installs the build tree BUILD, and fails unless the project CONSUMER builds and passes its tests
# with what that wrote, moved to another folder, and nothing else (#45). All from
# tests/CMakeLists.txt: CONFIG the configuration, VERSION the project's, GENERATOR, PLATFORM and
# TOOLSET what the build was made with, CACHE a file of its compilers and flags, DIR a folder of
# this test's own. Where hydroid-res holds the pugixml and expat fetched for it, PUGIXML and EXPAT
# are the sources of others, which the consumer has as well, and STATIC_LIBRARY is the name of its
# file if it is a static one, which must define nothing by a name of theirs (#434).

function(run what)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${what} failed (${result}):\n${out}")
  endif()
endfunction()

file(REMOVE_RECURSE ${DIR})
run("cmake --install"
  ${CMAKE_COMMAND} --install ${BUILD} --config "${CONFIG}" --prefix ${DIR}/made)
file(RENAME ${DIR}/made ${DIR}/prefix)

# hydroid-res and hydroid-rc alone, nothing of a dependency.
file(GLOB_RECURSE files RELATIVE ${DIR}/prefix ${DIR}/prefix/*)
foreach(file IN LISTS files)
  if(NOT file MATCHES "hydroid" OR file MATCHES "pugi|expat|gtest|nlohmann")
    message(FATAL_ERROR "cmake --install wrote ${file}")
  endif()
endforeach()
foreach(name IN ITEMS LICENSE THIRD_PARTY_NOTICES.txt hydroid_res.h hydroid/res/VersionNumber.h)
  if(NOT "${files}" MATCHES "/${name}(;|$)")
    message(FATAL_ERROR "cmake --install wrote no ${name}, but ${files}")
  endif()
endforeach()

if(STATIC_LIBRARY)
  file(GLOB_RECURSE library ${DIR}/prefix/${STATIC_LIBRARY})
  if(NOT library)
    message(FATAL_ERROR "cmake --install wrote no ${STATIC_LIBRARY}, but ${files}")
  endif()
  run("Checking the symbols of ${STATIC_LIBRARY}"
    ${CMAKE_COMMAND} -DLIBRARY=${library} -DBUILD=${BUILD}
      -P ${CMAKE_CURRENT_LIST_DIR}/CheckSymbols.cmake)
endif()

# Nor does the package name a folder of this machine.
file(GLOB_RECURSE scripts ${DIR}/prefix/*.cmake)
foreach(script IN LISTS scripts)
  file(READ ${script} text)
  foreach(folder IN ITEMS ${BUILD} ${CONSUMER} ${DIR}/made)
    string(FIND "${text}" "${folder}" at)
    if(NOT at EQUAL -1)
      message(FATAL_ERROR "${script} names ${folder}")
    endif()
  endforeach()
endforeach()

set(generator -G ${GENERATOR})
if(PLATFORM)
  list(APPEND generator -A ${PLATFORM})
endif()
if(TOOLSET)
  list(APPEND generator -T ${TOOLSET})
endif()
run("Configuring the consumer"
  ${CMAKE_COMMAND} -S ${CONSUMER} -B ${DIR}/build ${generator} -C ${CACHE}
    -Dhydroid-res_ROOT=${DIR}/prefix -DHYDROID_RES_VERSION=${VERSION}
    -DCONSUMER_PUGIXML=${PUGIXML} -DCONSUMER_EXPAT=${EXPAT})
file(STRINGS ${DIR}/build/CMakeCache.txt found REGEX "^hydroid-res_DIR:")
string(FIND "${found}" "${DIR}/prefix/" at)
if(at EQUAL -1)
  message(FATAL_ERROR "The consumer found another hydroid-res: ${found}")
endif()
run("Building the consumer" ${CMAKE_COMMAND} --build ${DIR}/build --config "${CONFIG}")
run("Running the consumer"
  ${CMAKE_CTEST_COMMAND} --test-dir ${DIR}/build -C "${CONFIG}" --output-on-failure
    --no-tests=error)
file(REMOVE_RECURSE ${DIR})
