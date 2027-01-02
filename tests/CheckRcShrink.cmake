# Fails unless hydroid-rc shrink writes a framework with what is public in it alone, what --keep
# names and what those lead to, which an app is compiled with and loads with as with the whole one,
# copies the files that are left, and says why where it does not, with nothing written (#489). RC is
# hydroid-rc and DIR a folder of the build tree to write in, both from tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
file(WRITE "${DIR}/framework/values/v.xml" "<resources>
  <public type=\"attr\" name=\"theme\" id=\"0x01010000\"/>
  <attr name=\"theme\" format=\"reference\"/>
  <public type=\"attr\" name=\"label\" id=\"0x01010001\"/>
  <attr name=\"label\" format=\"reference|string\"/>
  <attr name=\"secret\" format=\"integer\"><enum name=\"one\" value=\"1\"/></attr>
  <public type=\"string\" name=\"ok\"/><string name=\"ok\">@string/behind</string>
  <string name=\"behind\">OK</string><string name=\"hidden\">Hidden</string>
  <string name=\"never\">Never</string>
  <public type=\"drawable\" name=\"icon\"/><public type=\"drawable\" name=\"list\"/>
</resources>\n")
file(WRITE "${DIR}/framework/drawable/list.xml" "<list><item a=\"@drawable/item\"/></list>\n")
file(WRITE "${DIR}/framework/drawable-hdpi/icon.png" "the icon")
file(WRITE "${DIR}/framework/drawable/item.png" "the item")
file(WRITE "${DIR}/framework/drawable/unused.png" "unused")
file(WRITE "${DIR}/framework/raw/kept.bin" "kept")
file(WRITE "${DIR}/app/values/v.xml" "<resources>
  <string name=\"ok\">@android:string/ok</string></resources>\n")
file(WRITE "${DIR}/private/values/v.xml" "<resources>
  <string name=\"hidden\">@*android:string/hidden</string>
  <style name=\"S\"><item name=\"*android:secret\">one</item></style></resources>\n")
file(WRITE "${DIR}/alone/values/v.xml" "<resources><string name=\"s\">x</string></resources>\n")

# Fails unless hydroid-rc, with the arguments after WHY, ends with CODE, prints nothing on stdout,
# and on stderr what matches WHY, or nothing if that is "". It is run in DIR.
function(run code why)
  execute_process(COMMAND "${RC}" ${ARGN} WORKING_DIRECTORY "${DIR}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err ENCODING UTF8)
  if(why STREQUAL "")
    set(why "^$")
  endif()
  if(NOT result EQUAL code OR NOT out STREQUAL "" OR NOT err MATCHES "${why}")
    message(FATAL_ERROR "hydroid-rc ${ARGN} ends with ${result}, not ${code} and \"${why}\":\n"
      "${out}${err}")
  endif()
endfunction()

# Fails unless the resources in FILE are those after it.
function(expect_resources file)
  execute_process(COMMAND "${RC}" dump "${DIR}/${file}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err ENCODING UTF8)
  string(REGEX MATCHALL "resource 0x[0-9a-f]+ [^ \n]+" lines "${out}")
  set(names "")
  foreach(line IN LISTS lines)
    string(REGEX REPLACE ".* " "" name "${line}")
    list(APPEND names "${name}")
  endforeach()
  list(SORT names)
  if(NOT result EQUAL 0 OR NOT names STREQUAL "${ARGN}")
    message(FATAL_ERROR "${file} has ${names}, not ${ARGN}:\n${out}${err}")
  endif()
endfunction()

# Fails unless the files in FOLDER are those after it, by their paths in it.
function(expect_files folder)
  file(GLOB_RECURSE files RELATIVE "${DIR}/${folder}" "${DIR}/${folder}/*")
  list(SORT files)
  if(NOT files STREQUAL "${ARGN}")
    message(FATAL_ERROR "${folder} has ${files}, not ${ARGN}")
  endif()
endfunction()

run(0 "" compile framework -o whole.hrt --files whole android)
set(icon res/drawable-hdpi-v4/icon.png)
expect_files(whole ${icon} res/drawable/item.png res/drawable/unused.png res/raw/kept.bin)

set(public attr/label attr/theme drawable/icon drawable/item drawable/list string/behind string/ok)
run(0 "" shrink whole.hrt -o small.hrt)
expect_resources(small.hrt ${public})
run(0 "" shrink whole.hrt --files small --files-from whole -o small2.hrt)
expect_files(small ${icon} res/drawable/item.png)
file(READ "${DIR}/small/${icon}" copied)
file(SHA256 "${DIR}/small.hrt" small)
file(SHA256 "${DIR}/small2.hrt" small2)
if(NOT copied STREQUAL "the icon" OR NOT small STREQUAL small2)
  message(FATAL_ERROR "The icon is '${copied}', or the .hrt file is another with --files")
endif()

# An app is compiled with it, and loads with that and no other, unless it is linked again.
foreach(framework IN ITEMS whole small)
  run(0 "" compile app -o of_${framework}.hrt --framework ${framework}.hrt com.app)
  execute_process(COMMAND "${RC}" pick of_${framework}.hrt "" --framework ${framework}.hrt
    --resolve WORKING_DIRECTORY "${DIR}"
    RESULT_VARIABLE result OUTPUT_VARIABLE ${framework} ERROR_VARIABLE err ENCODING UTF8)
  if(NOT result EQUAL 0 OR NOT ${framework} MATCHES " -> \\(\\) \"OK\"")
    message(FATAL_ERROR "With the ${framework} framework the app has:\n${${framework}}${err}")
  endif()
endforeach()
if(NOT whole STREQUAL small)
  message(FATAL_ERROR "The app has with the smaller framework:\n${small}not:\n${whole}")
endif()
execute_process(COMMAND "${RC}" dump of_whole.hrt --framework small.hrt WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE result ERROR_VARIABLE err ENCODING UTF8)
if(NOT result EQUAL 1 OR NOT err MATCHES "it was compiled with another package android")
  message(FATAL_ERROR "The app loads with another framework than its own: ${result}\n${err}")
endif()

# One that names what is private says what with the whole framework, and is compiled with the one
# that has that too.
run(1 "android:string/hidden" compile private -o no.hrt --framework small.hrt com.private)
run(0 "" compile private -o private.hrt --framework whole.hrt com.private)
execute_process(COMMAND "${RC}" needs private.hrt WORKING_DIRECTORY "${DIR}"
  OUTPUT_FILE "${DIR}/needs.txt" RESULT_VARIABLE result)
file(WRITE "${DIR}/more.txt" "# What the code finds by name.\n\nandroid:raw/kept\n")
run(0 "" shrink whole.hrt -o more.hrt --keep needs.txt --keep more.txt --files-from whole
  --files more)
set(private attr/label attr/theme "^attr-private/secret" drawable/icon drawable/item drawable/list
  id/one raw/kept string/behind string/hidden string/ok)
list(SORT private)
expect_resources(more.hrt ${private})
expect_files(more ${icon} res/drawable/item.png res/raw/kept.bin)
run(0 "" compile private -o private.hrt --framework more.hrt com.private)

# What is wrong is an error, and then nothing is written.
run(0 "" compile alone -o alone.hrt com.alone)
run(0 "" compile alone -o android.hrt android)
run(1 "^error: shrink takes a .hrt file, not a folder\n$" shrink framework -o no.hrt)
run(1 "^error: [^\n]*missing.hrt: cannot read the file\n$" shrink missing.hrt -o no.hrt)
foreach(file IN ITEMS alone android)
  run(1 "^error: [^\n]*${file}.hrt: not the framework, which is all that shrink takes\n$"
    shrink ${file}.hrt -o no.hrt)
endforeach()
run(1 "^error: [^\n]*of_whole.hrt: " shrink of_whole.hrt -o no.hrt)
file(WRITE "${DIR}/wrong.txt" "android:string/ok\nandroid:string/none\nok\n")
run(1 "^error: [^\n]*wrong.txt:2: there is no android:string/none
error: [^\n]*wrong.txt:3: 'ok' is not the name of a resource, as android:string/ok\n$"
  shrink whole.hrt -o no.hrt --keep needs.txt --keep wrong.txt)
run(1 "^error: [^\n]*none.txt: cannot read the file" shrink whole.hrt -o no.hrt --keep none.txt)
string(ASCII 255 254 utf16)
file(WRITE "${DIR}/utf16.txt" "${utf16}a")
run(1 "^error: [^\n]*utf16.txt: the file is UTF-16: write it in UTF-8\n$"
  shrink whole.hrt -o no.hrt --keep utf16.txt)

# Nor does it write over what it reads.
file(SHA256 "${DIR}/whole.hrt" whole)
file(MAKE_DIRECTORY "${DIR}/in/res/drawable-hdpi-v4" "${DIR}/keep/res/drawable")
file(COPY_FILE "${DIR}/whole.hrt" "${DIR}/in/${icon}")
file(COPY_FILE "${DIR}/needs.txt" "${DIR}/keep/res/drawable/item.png")
set(files --files-from whole --files)
run(1 "the .hrt file would replace the file it is made from: give -o another"
  shrink whole.hrt -o ./whole.hrt)
run(1 "the .hrt file would replace that of --keep" shrink whole.hrt -o needs.txt --keep needs.txt)
run(1 "the .hrt file would be put in the folder of --files-from"
  shrink whole.hrt -o whole/res/raw/no.hrt ${files} new)
run(1 "the .hrt file would replace a file that --files copies"
  shrink whole.hrt -o new/${icon} ${files} new)
run(1 "the files would be copied into the folder of --files-from: give --files another"
  shrink whole.hrt -o no.hrt ${files} whole)
run(1 "a copy would replace the file it is made from" shrink in/${icon} -o no.hrt ${files} in)
run(1 "a copy would replace the file of --keep"
  shrink whole.hrt -o no.hrt --keep keep/res/drawable/item.png ${files} keep)
run(1 "cannot read the file" shrink whole.hrt -o no.hrt --files-from small/res --files new)
foreach(file IN ITEMS whole.hrt in/${icon})
  file(SHA256 "${DIR}/${file}" hash)
  if(NOT hash STREQUAL whole)
    message(FATAL_ERROR "hydroid-rc shrink changes ${file}, which it reads")
  endif()
endforeach()
expect_files(whole ${icon} res/drawable/item.png res/drawable/unused.png res/raw/kept.bin)
if(EXISTS "${DIR}/no.hrt")
  message(FATAL_ERROR "hydroid-rc shrink fails, and writes a file")
endif()

foreach(arguments IN ITEMS "" "-o" "--keep;needs.txt" "-o;no.hrt;--files;new"
    "-o;no.hrt;--files-from;whole" "-o;no.hrt;-o;no.hrt" "-o;no.hrt;android"
    "-o;no.hrt;--keep" "-o;no.hrt;--framework;small.hrt")
  run(2 "^usage:" shrink whole.hrt ${arguments})
endforeach()
run(2 "^usage:" shrink)
message(STATUS "hydroid-rc makes the framework smaller")
file(REMOVE_RECURSE "${DIR}")
