# Fails unless hydroid-rc writes the constants of a package that it is asked for and nothing else:
# compile and constants the same, not again what is there already, nothing over what it reads, and
# nothing at all where two would have one name. What is in the files is for ConstantsTest.cpp. RC is
# hydroid-rc and DIR a folder of the build tree to write in, both from tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
set(res "${DIR}/app/res")
file(WRITE "${res}/raw/data.bin" "one")
file(WRITE "${res}/values/v.xml" "<resources><string name=\"s\">x</string></resources>\n")
file(WRITE "${DIR}/fw/res/values/v.xml" "<resources>
  <public type=\"attr\" name=\"id\" id=\"0x010100d0\"/><attr name=\"id\"/><attr name=\"hidden\"/>
  </resources>\n")

# Fails unless hydroid-rc, with the arguments after WHY, ends with CODE, prints nothing on stdout,
# and on stderr what matches WHY, or nothing if that is "".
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

# Fails unless the files in FOLDER are those after it, by their paths in it.
function(expect_files folder)
  file(GLOB_RECURSE files RELATIVE "${folder}" "${folder}/*")
  list(SORT files)
  if(NOT files STREQUAL "${ARGN}")
    message(FATAL_ERROR "${folder} has ${files}, not ${ARGN}")
  endif()
endfunction()

function(expect_text file text)
  file(READ "${DIR}/${file}" read)
  string(FIND "${read}" "${text}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${file} has no \"${text}\":\n${read}")
  endif()
endfunction()

# The same from the folder, as it is compiled and not, and from the .hrt file.
set(files --r-swift R.swift --r-cpp R.h --r-csharp R.cs)
file(MAKE_DIRECTORY "${DIR}/one" "${DIR}/two" "${DIR}/three")
string(REGEX REPLACE "(R\\.[a-z]+)" "one/\\1" one "${files}")
string(REGEX REPLACE "(R\\.[a-z]+)" "two/\\1" two "${files}")
string(REGEX REPLACE "(R\\.[a-z]+)" "three/\\1" three "${files}")
set(in --r-namespace app.views --r-public)
run(0 "" compile app/res -o app.hrt ${one} ${in})
run(0 "" constants app/res ${two} ${in})
run(0 "" constants app.hrt ${three} ${in})
expect_text(one/R.swift "public enum app {\n    public enum views {\n        public enum R {\n")
expect_text(one/R.swift " s: Swift.UInt32 = 0x7f020000\n")
expect_text(one/R.h "namespace app::views::R {\n")
expect_text(one/R.h " s = 0x7f020000;\n")
expect_text(one/R.cs "namespace app.views\n{\n    public static class R\n")
expect_text(one/R.cs " s = 0x7f020000;\n")
foreach(folder IN ITEMS one two three)
  expect_files("${DIR}/${folder}" R.cs R.h R.swift)
  foreach(file IN ITEMS R.cs R.h R.swift)
    file(SHA256 "${DIR}/one/${file}" expected)
    file(SHA256 "${DIR}/${folder}/${file}" hash)
    if(NOT hash STREQUAL expected)
      message(FATAL_ERROR "${folder}/${file} is not one/${file}")
    endif()
  endforeach()
endforeach()
# It is compiled the same with them and without.
run(0 "" compile app/res -o alone.hrt)
file(SHA256 "${DIR}/app.hrt" expected)
file(SHA256 "${DIR}/alone.hrt" hash)
if(NOT hash STREQUAL expected)
  message(FATAL_ERROR "The .hrt file is another with constants")
endif()

# Of the framework only what is public.
run(0 "" compile fw/res -o fw.hrt android)
run(0 "" constants fw.hrt --r-cpp android_R.h --r-namespace android)
expect_text(android_R.h "namespace android::R {\n")
expect_text(android_R.h "inline constexpr ::std::uint32_t id = 0x010100d0;\n")
file(READ "${DIR}/android_R.h" read)
if(read MATCHES "hidden")
  message(FATAL_ERROR "android_R.h has what is not public")
endif()

# As in the README, for an app that names an attribute of the framework.
file(WRITE "${DIR}/view/res/values/v.xml" "<resources xmlns:android=\"http://schemas.android.com/apk/res/android\">
  <string name=\"title\">x</string>
  <declare-styleable name=\"MyView\"><attr name=\"android:id\"/></declare-styleable>
  </resources>\n")
file(MAKE_DIRECTORY "${DIR}/view/made")
run(0 "" compile view/res -o view/made/app.hrt --framework fw.hrt --r-cpp view/made/R.h
  --r-swift view/made/R.swift --r-csharp view/made/R.cs com.example)
expect_text(view/made/R.h " MyView_android_id = 0;\n")
expect_text(view/made/R.swift " MyView_android_id: Swift.Int = 0\n")
expect_text(view/made/R.cs " MyView_android_id = 0;\n")

# A file that is as it should be is not written, and has the time it had. One that is not is written:
# with other text, and with more after its own.
set(times "%s.%f")
file(TIMESTAMP "${DIR}/one/R.h" before "${times}")
file(APPEND "${DIR}/one/R.swift" "// more\n")
file(APPEND "${DIR}/one/R.cs" "// more\n")
file(TIMESTAMP "${DIR}/app.hrt" hrt_before "${times}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 1.1)
run(0 "" compile app/res -o app.hrt ${one} ${in})
file(TIMESTAMP "${DIR}/one/R.h" after "${times}")
file(TIMESTAMP "${DIR}/app.hrt" hrt_after "${times}")
if(before STREQUAL "" OR NOT after STREQUAL before)
  message(FATAL_ERROR "R.h is written again: at ${before}, and ${after}")
endif()
if(hrt_after STREQUAL hrt_before)
  message(FATAL_ERROR "app.hrt is not written again, so the times tell nothing: ${hrt_after}")
endif()
foreach(file IN ITEMS R.cs R.h R.swift)
  file(SHA256 "${DIR}/two/${file}" expected)
  file(SHA256 "${DIR}/one/${file}" hash)
  if(NOT hash STREQUAL expected)
    message(FATAL_ERROR "one/${file} is not written again")
  endif()
endforeach()
file(WRITE "${res}/values/more.xml" "<resources><string name=\"t\">x</string></resources>\n")
run(0 "" constants app/res --r-cpp one/R.h)
expect_text(one/R.h " t = 0x7f020001;\n")
file(REMOVE "${res}/values/more.xml")

# Not over what it reads, nor into the folder, nor one over another.
file(SHA256 "${DIR}/app.hrt" app)
file(SHA256 "${DIR}/fw.hrt" fw)
set(no -o no.hrt)
set(would "the file of constants would")
run(1 "${would} replace the file it is made from: give --r-cpp another\n$"
  constants app.hrt --r-cpp app.hrt)
run(1 "${would} be put in the folder it is made from: give --r-swift another\n$"
  constants app/res --r-swift app/res/raw/R.swift)
run(1 "${would} be put in the folder it is made from: give --r-csharp another\n$"
  compile app/res ${no} --r-csharp app/res/raw/R.cs)
run(1 "${would} replace that of --framework: give --r-cpp another\n$"
  constants app/res --r-cpp fw.hrt --framework fw.hrt)
run(1 "${would} replace that of -I: give --r-cpp another\n$"
  compile app/res ${no} --r-cpp fw.hrt -I fw.hrt)
run(1 "${would} be put in the folder of --framework: give --r-cpp another\n$"
  compile app/res ${no} --r-cpp fw/res/raw/R.h --framework fw/res)
run(1 "${would} replace that of -o: give --r-cpp another\n$"
  compile app/res ${no} --r-cpp one/../no.hrt)
run(1 "${would} replace that of --r-swift: give --r-cpp another\n$"
  constants app/res --r-swift no.h --r-cpp no.h)
run(1 "${would} replace a file that --files copies: give --r-cpp another\n$"
  compile app/res ${no} --files new --r-cpp new/res/raw/data.bin)
file(SHA256 "${DIR}/app.hrt" app_after)
file(SHA256 "${DIR}/fw.hrt" fw_after)
if(NOT "${app_after} ${fw_after}" STREQUAL "${app} ${fw}")
  message(FATAL_ERROR "hydroid-rc writes over a .hrt file that it reads")
endif()

# An error before anything is written: two of one name, a namespace that is none, and no folder.
file(WRITE "${DIR}/two-names/values/v.xml"
  "<resources><string name=\"a.b\">x</string><string name=\"a_b\">x</string></resources>\n")
run(1 "^error: string/a\\.b and string/a_b would both be R::string::a_b: rename one\n$"
  compile two-names ${no} --files new --r-cpp no.h)
run(1 "^error: string/a\\.b and string/a_b would both be R\\.string\\.a_b: rename one\n$"
  constants two-names --r-swift no.h)
run(0 "" compile two-names -o two-names.hrt)
foreach(name IN ITEMS app::views app. 1st a-b)
  run(1 "^error: --r-namespace takes a name, as app or app\\.views\n$"
    compile app/res ${no} --files new --r-cpp no.h --r-namespace ${name})
endforeach()
run(1 "^error: --r-namespace Swift would hide the module Swift, [^\n]*\n$"
  compile app/res ${no} --files new --r-swift no.h --r-namespace app.Swift)
run(1 "none/R.h: cannot write the file: [Nn]o such file or directory\n$"
  compile app/res ${no} --r-cpp none/R.h)

# What says nothing, or not for that command.
run(2 "^usage:" constants app/res)
run(2 "^usage:" constants app/res --r-public)
run(2 "^usage:" compile app/res ${no} --r-namespace app)
run(2 "^usage:" compile app/res ${no} --r-public)
run(2 "^usage:" constants app/res --r-cpp no.h --r-cpp no2.h)
run(2 "^usage:" constants app/res --r-cpp --r-public)
run(2 "^usage:" constants app/res --r-cpp no.h ${no})
run(2 "^usage:" constants app/res --r-cpp no.h --files new)
run(2 "^usage:" dump app/res --r-cpp no.h)
run(2 "^usage:" xmltree app/res --r-cpp no.h)
foreach(file IN ITEMS no.hrt no.h no2.h new)
  if(EXISTS "${DIR}/${file}")
    message(FATAL_ERROR "hydroid-rc that fails writes ${file}")
  endif()
endforeach()
expect_files("${res}" raw/data.bin values/v.xml)
expect_files("${DIR}/fw/res" values/v.xml)
