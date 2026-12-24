# Fails if a static hydroid-res defines a symbol that another library of the same program may too:
# one of the pugixml and expat inside it under the name that everyone's has (#434). LIBRARY is the
# file, BUILD the build tree that made it, whose compiler's nm or dumpbin reads it. The tests of
# CheckInstall.cmake and the scripts of scripts/package/ run it.

file(STRINGS ${BUILD}/CMakeCache.txt tools REGEX "^CMAKE_(NM|LINKER):")
foreach(tool IN LISTS tools)
  if(tool MATCHES "^(CMAKE_[A-Z]+):[A-Z]+=(.*)$")
    set(${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
  endif()
endforeach()
if(CMAKE_NM)
  set(command ${CMAKE_NM} -g)
  if(CMAKE_HOST_APPLE)
    list(APPEND command -arch all)
  endif()
  # "<address> <type> <name>", with no address where a symbol is only used.
  set(defined "^[0-9a-fA-F]+ +[A-Za-z] (.+)$")
else()
  get_filename_component(folder "${CMAKE_LINKER}" DIRECTORY)
  set(command ${folder}/dumpbin.exe -nologo -linkermember:1)
  set(defined "^ *[0-9A-F]+ (.+)$")
endif()
execute_process(COMMAND ${command} ${LIBRARY}
  RESULT_VARIABLE result OUTPUT_VARIABLE symbols ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "${command} ${LIBRARY} failed (${result}):\n${errors}")
endif()

set(count 0)
set(foreign "")
string(REGEX REPLACE "\r?\n" ";" symbols "${symbols}")
foreach(symbol IN LISTS symbols)
  if(NOT symbol MATCHES "${defined}")
    continue()
  endif()
  set(name "${CMAKE_MATCH_1}")
  # Every C name has an underscore before it there. Not string(REGEX REPLACE "^_"), which takes the
  # second one of "__Z" away too before CMake 4.1.
  if(CMAKE_NM AND CMAKE_HOST_APPLE AND name MATCHES "^_(.*)$")
    set(name "${CMAKE_MATCH_1}")
  endif()
  if(name MATCHES "hydroid_res_version")
    math(EXPR count "${count} + 1")
  endif()
  if(name MATCHES "^(_Z|[?])")
    # C++. Names are "4pugi" or "@pugi@" in it, and "16hydroid_res_pugi" is another. MSVC's string
    # constants, "??_C@", have their text in their names.
    if(name MATCHES "[^_](pugi|XML_)" AND NOT name MATCHES "^[?][?]_C@")
      list(APPEND foreign "${name}")
    endif()
  elseif(NOT LIBRARY MATCHES "[.]lib$")
    # C, where every name is to be hydroid-res's own. Those of the compiler start with two
    # underscores, or have a dot.
    if(NOT name MATCHES "^(hydroid_res_|__)|[.]")
      list(APPEND foreign "${name}")
    endif()
  elseif(name MATCHES "^_?(XML_|Xml|_INTERNAL_|g_|testing|unsignedChar)")
    # The headers of MSVC, which clang-cl takes too, define C functions as well, so in a .lib only
    # what expat's are like is looked for.
    list(APPEND foreign "${name}")
  endif()
endforeach()
# With nothing read, the above would pass vacuously.
if(count EQUAL 0)
  message(FATAL_ERROR "${command} ${LIBRARY} shows no hydroid_res_version:\n${errors}")
endif()
if(foreign)
  list(LENGTH foreign length)
  list(SUBLIST foreign 0 20 some)
  string(JOIN "\n  " some ${some})
  message(FATAL_ERROR
    "${LIBRARY} defines ${length} symbols that are not hydroid-res's own, as\n  ${some}")
endif()
