# Fails unless hydroid-rc dump and pick load a folder with the feature flags --feature-flags gives,
# as aapt2 does, and end with an error for a flag that is not given or is none (#309). RC is
# hydroid-rc and DIR a folder of the build tree to write in, both from tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
file(WRITE "${DIR}/values/v.xml" "<resources
    xmlns:android=\"http://schemas.android.com/apk/res/android\">
  <string name=\"s\">no</string>
  <string name=\"s\" android:featureFlag=\"a.b\">yes</string>
  <string name=\"t\" android:featureFlag=\"!c.d\">there</string>
</resources>\n")

# Fails unless hydroid-rc dump and pick, with the arguments after S and T, give string/s the value
# S, and string/t the value "there" or, if T is OFF, leave it out.
function(check s t)
  foreach(command IN ITEMS "dump;${DIR}" "pick;${DIR};land")
    execute_process(COMMAND "${RC}" ${command} ${ARGN}
      RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0)
      message(FATAL_ERROR "hydroid-rc ${command} ${ARGN} failed (${result}):\n${err}")
    endif()
    if(NOT out MATCHES "string/s[ \n]+\\(\\) \"${s}\"")
      message(FATAL_ERROR "hydroid-rc ${command} ${ARGN} gives string/s not \"${s}\":\n${out}")
    endif()
    if((t AND NOT out MATCHES "string/t[ \n]+\\(\\) \"there\"") OR (NOT t AND out MATCHES "string/t"))
      message(FATAL_ERROR "hydroid-rc ${command} ${ARGN}: string/t is not ${t}:\n${out}")
    endif()
  endforeach()
endfunction()

# Fails unless both end with CODE and WHY on stderr.
function(check_error code why)
  foreach(command IN ITEMS "dump;${DIR}" "pick;${DIR};land")
    execute_process(COMMAND "${RC}" ${command} ${ARGN}
      RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    string(FIND "${err}" "${why}" at)
    if(NOT result EQUAL code OR at EQUAL -1 OR NOT out STREQUAL "")
      message(FATAL_ERROR "hydroid-rc ${command} ${ARGN} ends with ${result}, not ${code} and "
        "\"${why}\":\n${out}${err}")
    endif()
  endforeach()
endfunction()

check(yes ON --feature-flags a.b:ro=true,c.d:ro=false)
check(no OFF --feature-flags a.b=false,c.d=true com.example)
# Each adds to those before it, and the last counts.
check(yes OFF com.example --feature-flags a.b=false,c.d=true --feature-flags a.b=true)

check_error(1 "Resource flag value undefined: 'a.b'")
check_error(1 "Resource flag value undefined: 'c.d'" --feature-flags a.b=true)
check_error(1 "error: Invalid value for feature flag 'a.b=1'" --feature-flags a.b=1)
check_error(1 "error: the package android is loaded with its own feature flags"
  --feature-flags a.b=true android)
check_error(2 "usage:" --feature-flags)
message(STATUS "hydroid-rc takes feature flags")
file(REMOVE_RECURSE "${DIR}")
