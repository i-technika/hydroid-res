separate_arguments(arguments UNIX_COMMAND "${request}")
list(POP_FRONT arguments expected)
list(JOIN arguments " " asked)

find_package(hydroid-res ${arguments} CONFIG)
set(found 0)
if(hydroid-res_FOUND)
  set(found 1)
endif()
if(NOT found EQUAL expected)
  message(SEND_ERROR "find_package(hydroid-res ${asked}) says ${found}, not ${expected}")
endif()

# Another hydroid-res may be looked for when this is not the one.
if(TARGET hydroid::res AND NOT found AND NOT "res" IN_LIST own)
  message(SEND_ERROR "find_package(hydroid-res ${asked}) made hydroid::res and says 0")
endif()
string(REPLACE "|" ";" with "${WITH}")
foreach(target IN LISTS with)
  if(NOT TARGET ${target})
    message(SEND_ERROR "find_package(hydroid-res ${asked}) made no ${target}")
  endif()
endforeach()
if(WITHOUT AND TARGET ${WITHOUT})
  message(SEND_ERROR "find_package(hydroid-res ${asked}) made ${WITHOUT}")
endif()

foreach(target IN LISTS own)
  get_target_property(aliased hydroid::${target} ALIASED_TARGET)
  if(NOT aliased STREQUAL "own-${target}")
    message(SEND_ERROR "hydroid::${target} is ${aliased} after find_package(hydroid-res ${asked})")
  endif()
endforeach()

# What a program of each configuration links.
if(TARGET hydroid::res AND NOT "res" IN_LIST own)
  file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/library-$<CONFIG>.txt
    CONTENT "$<TARGET_LINKER_FILE:hydroid::res>\n")
endif()
