# Fails unless hydroid-rc needs lists the resources of other packages that a .hrt file names, from
# the file alone, and the same whatever ids they had, and unless what is no such file is an error
# that says so (#468). RC is hydroid-rc, LATER tests/needs/later.hrt and DIR a folder of the build
# tree to write in, all from tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
file(WRITE "${DIR}/framework/values/v.xml" "<resources>
  <public type=\"attr\" name=\"theme\" id=\"0x01010000\"/>
  <attr name=\"theme\" format=\"reference\"/>
  <public type=\"attr\" name=\"label\" id=\"0x01010001\"/>
  <attr name=\"label\" format=\"reference|string\"/><attr name=\"secret\" format=\"integer\"/>
</resources>\n")
set(attrs "<public type=\"attr\" name=\"mode\"/>
  <attr name=\"mode\" format=\"string\"><enum name=\"on\" value=\"1\"/>
    <enum name=\"off\" value=\"-1\"/><enum name=\"unused\" value=\"7\"/></attr>
  <attr name=\"plain\" format=\"string\"/>
  <attr name=\"edge\" format=\"string\"><flag name=\"left\" value=\"0x10\"/>
    <flag name=\"top\" value=\"1\"/><flag name=\"end\" value=\"4\"/></attr>
  <public type=\"string\" name=\"title\"/><string name=\"title\">t</string>
  <string name=\"hidden\">h</string><string name=\"unused\">u</string>")
file(WRITE "${DIR}/app/values/v.xml" "<resources>${attrs}</resources>\n")
file(WRITE "${DIR}/app2/values/v.xml" "<resources><attr name=\"a\"/><bool name=\"b\">true</bool>
  <string name=\"a\">a</string>${attrs}</resources>\n")
file(WRITE "${DIR}/screen/values/v.xml" "<resources>
  <string name=\"own\">@com.app:string/title</string><string name=\"too\">@string/own</string>
  <string name=\"private\">@*com.app:string/hidden</string>
  <style name=\"S\"><item name=\"*com.app:edge\">top|left</item>
    <item name=\"com.app:mode\">off</item><item name=\"*android:secret\">1</item></style>
  <style name=\"T\"><item name=\"com.app:mode\">large</item>
    <item name=\"*com.app:edge\">a\\n\\u0001\\u0085\\u2028\\\"\\\\b=1|\\uac00</item>
    <item name=\"*com.app:plain\">not one that can be a name</item></style>
  <style name=\"U\"><item name=\"com.app:mode\">large</item></style>
</resources>\n")
file(WRITE "${DIR}/screen/layout/main.xml"
  "<V xmlns:android=\"http://schemas.android.com/apk/res/android\"
  xmlns:app=\"http://schemas.android.com/apk/res/com.app\"
  android:label=\"l\" app:mode=\"on\"><W app:mode=\"any text\"/></V>\n")
file(WRITE "${DIR}/alone/values/v.xml" "<resources><string name=\"s\">x</string></resources>\n")
file(WRITE "${DIR}/left/layout/main.xml"
  "<V xmlns:android=\"http://schemas.android.com/apk/res/android\" android:label=\"l\"/>\n")
file(WRITE "${DIR}/text.hrt" "not one, but long enough to be")

# Fails unless hydroid-rc, with the arguments after WHY, ends with CODE, prints OUT, and on stderr
# what matches WHY, or nothing if that is "".
function(run code expected why)
  execute_process(COMMAND "${RC}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err ENCODING UTF8)
  if(why STREQUAL "")
    set(why "^$")
  endif()
  if(NOT result EQUAL code OR NOT out STREQUAL expected OR NOT err MATCHES "${why}")
    message(FATAL_ERROR "hydroid-rc ${ARGN} ends with ${result}, not ${code} and \"${why}\":\n"
      "${out}${err}not:\n${expected}")
  endif()
endfunction()

string(ASCII 234 176 128 ga)  # U+AC00
run(0 "" "" compile "${DIR}/framework" -o "${DIR}/fw.hrt" android)
run(0 "" "" compile "${DIR}/app" -o "${DIR}/app.hrt" -I "${DIR}/fw.hrt" com.app)
run(0 "" "" compile "${DIR}/app2" -o "${DIR}/app2.hrt" -I "${DIR}/fw.hrt" com.app)
foreach(app IN ITEMS app app2)
  run(0 "" "" compile "${DIR}/screen" -o "${DIR}/of_${app}.hrt" --package-id 0x80
    -I "${DIR}/fw.hrt" -I "${DIR}/${app}.hrt" com.screen)
  # What is not public is there too, of an attr only the values that the screen uses, and of one
  # that has such values the texts too, each once and on one line.
  run(0 "android:attr/label PUBLIC type=reference|string
android:attr/secret type=integer
com.app:attr/edge type=string|flags
  left=0x00000010
  top=1
  \"a\\n\\u0001\\u0085\\u2028\\\"\\\\b=1|${ga}\"
com.app:attr/mode PUBLIC type=string|enum
  off=-1
  on=1
  \"any text\"
  \"large\"
com.app:attr/plain type=string
com.app:string/hidden
com.app:string/title PUBLIC
" "" needs "${DIR}/of_${app}.hrt")
endforeach()
file(SHA256 "${DIR}/of_app.hrt" one)
file(SHA256 "${DIR}/of_app2.hrt" two)
if(one STREQUAL two)
  message(FATAL_ERROR "The screen is compiled the same with either app")
endif()

# One that names nothing prints nothing.
run(0 "" "" compile "${DIR}/alone" -o "${DIR}/alone.hrt")
run(0 "" "" needs "${DIR}/alone.hrt")
# One compiled without the framework does not say what it names there.
run(0 "" "left.hrt: its XML files name something in the package android" compile "${DIR}/left"
  -o "${DIR}/left.hrt")
run(0 "" "^warning: [^\n]*left.hrt: its XML files name something in the package android that is "
  needs "${DIR}/left.hrt")

run(1 "" "^error: needs takes a .hrt file, not a folder\n$" needs "${DIR}/screen")
run(1 "" "^error: [^\n]*missing: cannot read the file\n$" needs "${DIR}/missing")
run(1 "" "^error: [^\n]*text.hrt: not a .hrt file\n$" needs "${DIR}/text.hrt")
# A file with the flag 0x80000000, which says that it has something a later version must link again.
run(1 "" "^error: [^\n]*later.hrt: a .hrt file of a later hydroid-res, which has what [^\n]*\n$"
  needs "${LATER}")
run(2 "" "^usage:" needs)
run(2 "" "^usage:" needs "${DIR}/of_app.hrt" com.screen)
run(2 "" "^usage:" needs "${DIR}/of_app.hrt" -I "${DIR}/app.hrt")
message(STATUS "hydroid-rc lists what a .hrt file needs")
file(REMOVE_RECURSE "${DIR}")
