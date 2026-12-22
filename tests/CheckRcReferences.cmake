# Fails unless hydroid-rc loads a framework with --framework, for the folder to name what is in it,
# prints the folder's own package alone, and with --resolve what each reference leads to on the
# device. RC is hydroid-rc and DIR a folder of the build tree to write in, both from
# tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
file(WRITE "${DIR}/framework/values/v.xml" "<resources>
  <color name=\"white\">#ffffffff</color><public type=\"color\" name=\"white\"/>
</resources>\n")
file(WRITE "${DIR}/app/values/v.xml" "<resources>
  <color name=\"a\">@color/b</color><color name=\"b\">@android:color/white</color>
  <color name=\"to_land\">@color/z</color>
</resources>\n")
file(WRITE "${DIR}/app/values-land/v.xml" "<resources>
  <color name=\"b\">#123456</color><color name=\"z\">#654321</color>
</resources>\n")

# Fails unless hydroid-rc, with the arguments after EXPECTED, prints EXPECTED.
function(check expected)
  execute_process(COMMAND "${RC}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "hydroid-rc ${ARGN} failed (${result}):\n${err}")
  endif()
  if(NOT out STREQUAL expected)
    message(FATAL_ERROR "hydroid-rc ${ARGN} prints:\n${out}not:\n${expected}")
  endif()
endfunction()

set(with_framework --framework "${DIR}/framework")
check("locale ()
resource 0x7f010000 color/a () @color/b -> () #ffffffff
resource 0x7f010001 color/b () @0x01010000 -> () #ffffffff
resource 0x7f010002 color/to_land () @color/z -> not found
resource 0x7f010003 color/z no value
" pick "${DIR}/app" port ${with_framework} --resolve)
check("locale ()
resource 0x7f010000 color/a () @color/b -> (land) #ff123456
resource 0x7f010001 color/b (land) #ff123456
resource 0x7f010002 color/to_land () @color/z -> (land) #ff654321
resource 0x7f010003 color/z (land) #ff654321
" pick "${DIR}/app" land --resolve ${with_framework})
check("Package name=com.example id=7f
  type color id=01 entryCount=4
    resource 0x7f010000 color/a
      () @color/b
    resource 0x7f010001 color/b
      () @0x01010000
      (land) #ff123456
    resource 0x7f010002 color/to_land
      () @color/z
    resource 0x7f010003 color/z
      (land) #ff654321
" dump "${DIR}/app" ${with_framework})
# The framework itself has the id 01.
check("Package name=android id=01
  type color id=01 entryCount=1
    resource 0x01010000 color/white PUBLIC
      () #ffffffff
" dump "${DIR}/framework" android)

execute_process(COMMAND "${RC}" dump "${DIR}/app" RESULT_VARIABLE result ERROR_VARIABLE err)
if(result EQUAL 0 OR NOT err MATCHES "android:color/white")
  message(FATAL_ERROR "hydroid-rc dump without the framework ends with ${result}:\n${err}")
endif()
# DIR has folders, but of no resources.
execute_process(COMMAND "${RC}" dump "${DIR}/app" --framework "${DIR}"
  RESULT_VARIABLE result ERROR_VARIABLE err)
if(result EQUAL 0 OR NOT err MATCHES "no resources; expected the framework's res/ folder")
  message(FATAL_ERROR "hydroid-rc dump with an empty framework ends with ${result}:\n${err}")
endif()
message(STATUS "hydroid-rc follows references into the framework")
file(REMOVE_RECURSE "${DIR}")
