# Installs the build tree BUILD, and fails unless find_package takes of that what it should: the
# versions (#443), the components (#441), and for each configuration of a project the library with
# its C runtime (#437). CONFIG is the configuration, VERSION the project's, MULTI_CONFIG whether the
# generator has several configurations, DIR a folder of this test's own; Nested.cmake says the rest.
include(${CMAKE_CURRENT_LIST_DIR}/Nested.cmake)

# Configures finder/, which fails unless each request is answered as it says, with ARGN. CACHE says
# where the pugixml and expat of HYDROID_RES_USE_SYSTEM_DEPS are, which a static library asks for.
function(find requests)
  file(REMOVE_RECURSE ${DIR}/build)
  run("Asking for hydroid-res"
    ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_LIST_DIR}/finder -B ${DIR}/build ${generator}
      -C ${CACHE} -UCMAKE_MSVC_RUNTIME_LIBRARY
      -Dhydroid-res_ROOT=${DIR}/prefix "-DREQUESTS=${requests}" ${ARGN})
  set(output "${output}" PARENT_SCOPE)
endfunction()

file(REMOVE_RECURSE ${DIR})
run("cmake --install"
  ${CMAKE_COMMAND} --install ${BUILD} --config "${CONFIG}" --prefix ${DIR}/prefix)
file(GLOB_RECURSE package ${DIR}/prefix/hydroid-res-config.cmake)
get_filename_component(package ${package} DIRECTORY)

# This version, and a later minor one of the same major.
string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\." major_minor ${VERSION})
set(major ${CMAKE_MATCH_1})
set(minor ${CMAKE_MATCH_2})
math(EXPR next_major "${major} + 1")
math(EXPR next_minor "${minor} + 1")
math(EXPR later_minor "${minor} + 3")
set(asked "${major}.${minor}")
find("1|1 ${major}|1 ${asked}|1 ${VERSION} EXACT|1 ${asked}...<${major}.${next_minor}\
|1 ${asked}...<${next_major}|1 ${asked}...${major}.${later_minor}|0 ${major}.${next_minor}\
|0 ${next_major}")
set(version_file ${package}/hydroid-res-config-version.cmake)
file(READ ${version_file} this_version)
string(REPLACE "${VERSION}" "${major}.${later_minor}.0" later_version "${this_version}")
file(WRITE ${version_file} "${later_version}")
find("1 ${major}|1 ${asked}|1 ${asked}...<${next_major}|0 ${VERSION} EXACT\
|0 ${asked}...<${major}.${next_minor}|0 ${next_major}")
file(WRITE ${version_file} "${this_version}")

find("1 COMPONENTS rc|1 COMPONENTS res rc|1 COMPONENTS res OPTIONAL_COMPONENTS nothere\
|0 COMPONENTS nothere|0 COMPONENTS rc nothere")
# In a project that has a hydroid::res, and may have a hydroid::rc, for another library of it that
# looks for the package.
find("1|1 ${asked}|1 COMPONENTS rc" -DOWN=res -DWITH=hydroid::rc)
find("1|1 COMPONENTS rc" "-DOWN=res|rc" -DMSVC=ON -DCMAKE_BUILD_TYPE=Debug)
if(output MATCHES "another C runtime")
  message(FATAL_ERROR "The project's own hydroid::res is said to be of another C runtime:\n${output}")
endif()
file(REMOVE ${package}/hydroid-rc-targets.cmake)
find("1 COMPONENTS rc" "-DOWN=res|rc")
find("1|0 COMPONENTS rc" -DOWN=res -DWITHOUT=hydroid::rc)
find("1|1 COMPONENTS res|1 OPTIONAL_COMPONENTS rc|0 COMPONENTS rc|0 COMPONENTS res rc")
if(NOT output MATCHES "hydroid-rc is not installed")
  message(FATAL_ERROR "find_package does not say that hydroid-rc is missing:\n${output}")
endif()

# Fails unless a program of `config` links the library of `expected` where those of `installed` are,
# and that is said to be another C runtime's if `warned`.
function(links installed config expected warned)
  if(config STREQUAL "" AND MULTI_CONFIG)
    return()
  endif()
  file(GLOB files ${package}/hydroid-res-targets-*.cmake)
  file(REMOVE ${files})
  # As install(EXPORT) writes them.
  foreach(one IN LISTS installed)
    string(TOUPPER ${one} upper)
    file(WRITE ${package}/hydroid-res-targets-${one}.cmake
      "set_property(TARGET hydroid::res APPEND PROPERTY IMPORTED_CONFIGURATIONS ${upper})\n"
      "set_target_properties(hydroid::res PROPERTIES\n"
      "  IMPORTED_LOCATION_${upper} \"\${_IMPORT_PREFIX}/${one}\"\n"
      "  IMPORTED_IMPLIB_${upper} \"\${_IMPORT_PREFIX}/${one}\")\n")
  endforeach()
  set(option -DCMAKE_BUILD_TYPE=${config})
  if(MULTI_CONFIG)
    set(option -DCMAKE_CONFIGURATION_TYPES=${config})
  endif()
  find("1" ${option} ${ARGN})
  set(what "A program of '${config}' (${ARGN}), with a hydroid-res of ${installed},")
  file(STRINGS ${DIR}/build/request-1/library-${config}.txt library)
  if(NOT library STREQUAL "${DIR}/prefix/${expected}")
    message(FATAL_ERROR "${what} links ${library}, not ${expected}")
  endif()
  set(says OFF)
  if(output MATCHES "another C runtime")
    set(says ON)
  endif()
  if(NOT says STREQUAL warned)
    message(FATAL_ERROR "${what} was warned: ${says}\n${output}")
  endif()
endfunction()

# MSVC is what a compiler of it would set.
foreach(config IN ITEMS Release RelWithDebInfo MinSizeRel Profile "")
  links("debug;release" "${config}" release OFF -DMSVC=ON)
endforeach()
links("debug;release" Debug debug OFF -DMSVC=ON)
links("debug;minsizerel" Profile minsizerel OFF -DMSVC=ON)
links("release" Debug release ON -DMSVC=ON)
links("release" Debug release OFF)
links("release" Debug release OFF -DMSVC=ON -DCMAKE_MAP_IMPORTED_CONFIG_DEBUG=Release)
links("release" Debug release OFF -DMSVC=ON -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL)
links("debug" Release debug ON -DMSVC=ON)
links("debug" "" debug ON -DMSVC=ON)
links("debug" Release debug OFF)
file(REMOVE_RECURSE ${DIR})
