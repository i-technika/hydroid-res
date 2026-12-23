# Fails unless each command of hydroid-rc that loads a folder says on stderr which strings of it, and
# of the framework, are too large for an APK, and all the same prints what it does and ends with 0
# (#394). RC is hydroid-rc and DIR a folder of the build tree to write in, both from
# tests/CMakeLists.txt.

string(REPEAT "x" 32768 long)
file(REMOVE_RECURSE "${DIR}")
foreach(folder IN ITEMS app framework)
  file(WRITE "${DIR}/${folder}/values/${folder}.xml"
    "<resources><string name=\"s\">${long}</string></resources>\n")
endforeach()
file(WRITE "${DIR}/app/xml/a.xml" "<a/>\n")
file(WRITE "${DIR}/short/values/short.xml" "<resources><string name=\"s\">x</string></resources>\n")

# Fails unless hydroid-rc, with the arguments after TOLD, ends with 0, prints EXPECTED on stdout, and
# on stderr an error for the string of each of the folders TOLD, in turn, and nothing else.
function(check expected told)
  execute_process(COMMAND "${RC}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "hydroid-rc ${ARGN} failed (${result}):\n${err}")
  endif()
  if(NOT out STREQUAL expected)
    message(FATAL_ERROR "hydroid-rc ${ARGN} prints:\n${out}not:\n${expected}")
  endif()
  set(lines "")
  foreach(folder IN LISTS told)
    string(APPEND lines "error: [^\n]*${folder}\\.xml:1: string too large to encode using UTF-8 "
      "written instead as 'STRING_TOO_LARGE'[^\n]*\n")
  endforeach()
  if(NOT err MATCHES "^${lines}$")
    message(FATAL_ERROR "hydroid-rc ${ARGN} says:\n${err}not an error for each of: ${told}")
  endif()
endfunction()

set(of_dump "Package name=com.example id=7f
  type string id=01 entryCount=1
    resource 0x7f010000 string/s
      () \"STRING_TOO_LARGE\"
  type xml id=02 entryCount=1
    resource 0x7f020000 xml/a
      () (file) res/xml/a.xml type=XML
")
set(of_pick "locale ()
resource 0x7f010000 string/s () \"STRING_TOO_LARGE\"
resource 0x7f020000 xml/a () (file) res/xml/a.xml type=XML
")
set(of_xmltree "# res/xml/a.xml\nE: a (line=1)\n")
foreach(command IN ITEMS dump pick xmltree)
  set(args ${command} "${DIR}/app")
  if(command STREQUAL "pick")
    list(APPEND args port)
  endif()
  check("${of_${command}}" "app" ${args})
  check("${of_${command}}" "framework;app" ${args} --framework "${DIR}/framework")
endforeach()
# The framework as the folder itself.
check("Package name=android id=01
  type string id=01 entryCount=1
    resource 0x01010000 string/s
      () \"STRING_TOO_LARGE\"
" "framework" dump "${DIR}/framework" android)
# Nothing is said of a folder with nothing to tell.
check("Package name=com.example id=7f
  type string id=01 entryCount=1
    resource 0x7f010000 string/s
      () \"x\"
" "" dump "${DIR}/short")
message(STATUS "hydroid-rc tells of strings too large")
file(REMOVE_RECURSE "${DIR}")
