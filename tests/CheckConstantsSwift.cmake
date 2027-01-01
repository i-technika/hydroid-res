# Fails unless constants/main.swift compiles with the Swift constants of hydroid-rc, without a
# warning, and finds in them the ids that the library does. SWIFTC is swiftc, INCLUDES the
# |-separated folders of hydroid_res.h and what it includes, LIBRARY hydroid-res to link, SOURCE the
# folder constants/, MADE the folder with what hydroid-rc made of it, and DIR a folder of the build
# tree to write in, all from tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}")
string(REPLACE "|" ";" includes "${INCLUDES}")
list(GET includes 0 include)
list(TRANSFORM includes PREPEND "-I")
get_filename_component(folder "${LIBRARY}" DIRECTORY)
set(code "${MADE}/R.swift" "${MADE}/android_R.swift" "${MADE}/files_R.swift")

# Runs the command after WHAT, which must end with 0.
function(run what)
  execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${DIR}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${what} (${result}):\n${out}")
  endif()
endfunction()

run("The constants do not compile in Swift"
  "${SWIFTC}" -warnings-as-errors ${includes} -import-objc-header "${include}/hydroid_res.h"
  ${code} "${SOURCE}/main.swift" "${LIBRARY}" -lc++ -Xlinker -rpath -Xlinker "${folder}"
  -o constants)
run("The constants of Swift are not those of the .hrt file"
  "${DIR}/constants" "${MADE}/framework.hrt" "${MADE}/constants.hrt" "${MADE}/files.hrt")

# In the Swift 6 language mode a constant that is not safe in every thread is an error.
execute_process(COMMAND "${SWIFTC}" --version OUTPUT_VARIABLE version ERROR_QUIET)
if(version MATCHES "Swift version ([0-9]+)" AND NOT CMAKE_MATCH_1 LESS 6)
  run("The constants do not compile in Swift 6"
    "${SWIFTC}" -warnings-as-errors -swift-version 6 -typecheck ${code})
endif()
