# Fails unless hydroid-rc compile writes what it is asked for and nothing else, also when several
# write the same files at once, and says on stderr why it does not, or what the .hrt file it wrote
# is not good for (#407 to #412). RC is hydroid-rc and DIR a folder of the build tree to write in,
# both from tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
set(res "${DIR}/app/res")
string(REPEAT "0123456789abcdef" 20000 icon)
file(WRITE "${res}/drawable-hdpi/icon.png" "${icon}")
file(WRITE "${res}/raw/data.bin" "one")
file(WRITE "${res}/values/v.xml" "<resources><string name=\"s\">x</string></resources>\n")

# Fails unless hydroid-rc, with the arguments after WHY, run in the folder `cwd`, ends with CODE,
# prints nothing on stdout, and on stderr what matches WHY, or nothing if that is "".
set(cwd "${DIR}")
function(run code why)
  execute_process(COMMAND "${RC}" ${ARGN} WORKING_DIRECTORY "${cwd}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err ENCODING UTF8)
  if(why STREQUAL "")
    set(why "^$")
  endif()
  if(NOT result EQUAL code OR NOT out STREQUAL "" OR NOT err MATCHES "${why}")
    message(FATAL_ERROR "In ${cwd} hydroid-rc ${ARGN} ends with ${result}, not ${code} and "
      "\"${why}\":\n${out}${err}")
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

function(expect_content file content)
  file(READ "${file}" read)
  if(NOT read STREQUAL content)
    message(FATAL_ERROR "${file} is not as it should be")
  endif()
endfunction()

set(sources drawable-hdpi/icon.png raw/data.bin values/v.xml)
set(copies files/res/drawable-hdpi-v4/icon.png files/res/raw/data.bin)

# Several at once, which a pipe of them is, as they read and print nothing. What is named as the
# temporary file was is another's, and stays.
run(0 "" compile "${res}" -o "${DIR}/alone.hrt")
file(SHA256 "${DIR}/alone.hrt" alone)
set(out "${DIR}/many")
file(WRITE "${out}/a.hrt.tmp" "another's")
file(WRITE "${out}/b.hrt.tmp/file" "another's")
set(command COMMAND "${RC}" compile "${res}" -o "${out}/a.hrt" --files "${out}/files")
foreach(round RANGE 1 12)
  execute_process(${command} ${command} ${command} ${command} ${command} ${command} ${command}
    ${command} RESULTS_VARIABLE results OUTPUT_VARIABLE printed ERROR_VARIABLE err ENCODING UTF8)
  file(SHA256 "${out}/a.hrt" hash)
  if(NOT results STREQUAL "0;0;0;0;0;0;0;0" OR NOT "${printed}${err}" STREQUAL ""
      OR NOT hash STREQUAL alone)
    message(FATAL_ERROR "8 of hydroid-rc compile at once end with ${results}:\n${printed}${err}")
  endif()
  expect_content("${out}/files/res/drawable-hdpi-v4/icon.png" "${icon}")
endforeach()
run(0 "" compile "${res}" -o "${out}/b.hrt")
expect_files("${out}" a.hrt a.hrt.tmp b.hrt b.hrt.tmp/file ${copies})
expect_content("${out}/a.hrt.tmp" "another's")
expect_content("${out}/b.hrt.tmp/file" "another's")

# Nor does it take the name of its own temporary file from one that has it, as one of a process
# that had its number may. exec leaves a process its number.
if(NOT CMAKE_HOST_WIN32)
  execute_process(
    COMMAND sh -c "mkdir \"$1\" && printf mine > \"$1/hydroid-rc-$$-0.tmp\" &&
      exec \"$2\" compile \"$3\" -o \"$1/a.hrt\"" sh "${DIR}/taken" "${RC}" "${res}"
    RESULT_VARIABLE result ERROR_VARIABLE err)
  file(GLOB taken "${DIR}/taken/*.tmp")
  if(NOT result EQUAL 0 OR NOT EXISTS "${DIR}/taken/a.hrt" OR NOT EXISTS "${taken}")
    message(FATAL_ERROR "hydroid-rc compile ends with ${result}, beside '${taken}':\n${err}")
  endif()
  expect_content("${taken}" "mine")
endif()

# A copy of a read-only file is not, so that it can be written again.
file(CHMOD "${res}/raw/data.bin" PERMISSIONS OWNER_READ)
foreach(time RANGE 1 2)
  run(0 "" compile "${res}" -o "${DIR}/twice/a.hrt" --files "${DIR}/twice")
  expect_content("${DIR}/twice/res/raw/data.bin" "one")
  file(APPEND "${DIR}/twice/res/raw/data.bin" "two")
endforeach()
file(CHMOD "${res}/raw/data.bin" PERMISSIONS OWNER_READ OWNER_WRITE)

# --files does not write to the folder that is compiled, whatever that is called.
set(into "the files would be copied into the res/ folder they are of")
set(no "${DIR}/no.hrt")
run(1 "${into}" compile "${res}" -o "${no}" --files "${DIR}/app")
run(1 "${into}" compile "${res}" -o "${no}" --files "${res}")
run(1 "${into}" compile "${res}" -o "${no}" --files "${res}/raw/new")
set(cwd "${DIR}/app")
run(1 "${into}" compile res -o "${no}" --files .)
run(1 "${into}" compile "${res}" -o "${no}" --files new/..)
set(cwd "${res}")
run(1 "${into}" compile . -o "${no}" --files new)
set(cwd "${DIR}")
if(EXISTS "${DIR}/APP/RES")
  run(1 "${into}" compile "${res}" -o "${no}" --files "${DIR}/APP")
endif()
# Windows makes a link only for who may.
file(CREATE_LINK "${DIR}/app" "${DIR}/link" RESULT linked SYMBOLIC)
if(linked EQUAL 0)
  run(1 "${into}" compile "${res}" -o "${no}" --files "${DIR}/link")
  run(1 "${into}" compile "${DIR}/link/res" -o "${no}" --files "${DIR}/app")
  file(MAKE_DIRECTORY "${DIR}/linked/res")
  file(CREATE_LINK "${res}/raw" "${DIR}/linked/res/raw" SYMBOLIC)
  run(1 "${into}" compile "${res}" -o "${no}" --files "${DIR}/linked")
  expect_files("${DIR}/linked/res/raw" data.bin)
elseif(NOT CMAKE_HOST_WIN32)
  message(FATAL_ERROR "No link: ${linked}")
endif()
expect_files("${res}" ${sources})
# Nor to the one it runs in where the path is empty, which ${ARGN} would leave out.
execute_process(COMMAND "${RC}" compile res -o "${no}" --files "" WORKING_DIRECTORY "${DIR}/app"
  RESULT_VARIABLE of_files ERROR_VARIABLE err_of_files)
execute_process(COMMAND "${RC}" compile res -o "" WORKING_DIRECTORY "${DIR}/app"
  RESULT_VARIABLE of_o ERROR_VARIABLE err_of_o)
if(NOT "${of_files} ${of_o}" STREQUAL "2 2" OR NOT err_of_files MATCHES "^usage:"
    OR NOT err_of_o MATCHES "^usage:")
  message(FATAL_ERROR "hydroid-rc compile with an empty path ends with ${of_files} and ${of_o}, "
    "not 2:\n${err_of_files}${err_of_o}")
endif()
expect_files("${DIR}/app" res/drawable-hdpi/icon.png res/raw/data.bin res/values/v.xml)
# A folder beside it is another, though its path starts alike.
run(0 "" compile "${res}" -o "${DIR}/beside.hrt" --files "${res}-files")
expect_files("${res}-files" res/drawable-hdpi-v4/icon.png res/raw/data.bin)

# Why it cannot write, in English and with no text of the system, and with nothing left behind.
run(1 "none/a.hrt: cannot write the file: [Nn]o such file or directory\n$"
  compile "${res}" -o "${DIR}/none/a.hrt")
file(WRITE "${DIR}/file" "")
set(why "[A-Za-z ]+")
if(CMAKE_HOST_WIN32)
  string(APPEND why " \\(Windows error [0-9]+\\)")
endif()
run(1 "cannot copy the file here: ${why}\n$" compile "${res}" -o "${no}" --files "${DIR}/file")
file(MAKE_DIRECTORY "${DIR}/folder/a.hrt")
run(1 "a.hrt: cannot write the file: ${why}\n$" compile "${res}" -o "${DIR}/folder/a.hrt")
expect_files("${DIR}/folder")

# What starts with a - is an option or an error, wherever it is.
foreach(arg IN ITEMS --framework=a.hrt --files=out --verbose -x -)
  run(2 "^usage:" compile "${res}" -o "${no}" ${arg})
  run(2 "^usage:" dump "${res}" ${arg})
  run(2 "^usage:" xmltree "${res}" ${arg})
  run(2 "^usage:" pick "${res}" port ${arg})
endforeach()
foreach(command IN ITEMS compile dump xmltree)
  run(2 "^usage:" ${command} -x -o "${no}")
  run(2 "^usage:" ${command} "${res}" --framework --feature-flags a.b=true)
endforeach()
run(2 "^usage:" compile "${res}" -o --files "${DIR}/new")
run(2 "^usage:" compile "${res}" -o "${no}" --files --min-sdk 30)
run(2 "^usage:" dump "${res}" -o "${no}")
run(2 "^usage:" pick "${res}" --locales ko)
run(2 "^usage:" pick "${res}" port --then --resolve)
if(EXISTS "${no}")
  message(FATAL_ERROR "hydroid-rc compile that fails writes a .hrt file")
endif()

# A .hrt file that is likely not what was meant is written, but told of.
run(0 "^warning: [^\n]*app: no resources; expected a res/ folder\n$"
  compile "${DIR}/app" -o "${DIR}/empty.hrt")
file(WRITE "${DIR}/names/layout/main.xml"
  "<View xmlns:android=\"http://schemas.android.com/apk/res/android\" android:id=\"@null\"/>\n")
file(WRITE "${DIR}/android/values/v.xml"
  "<resources><public type=\"attr\" name=\"id\" id=\"0x010100d0\"/>
  <attr name=\"id\" format=\"reference\"/></resources>\n")
run(0 "^warning: [^\n]*names.hrt: its XML files name something in the package android, [^\n]*\n$"
  compile "${DIR}/names" -o "${DIR}/names.hrt")
run(0 "" compile "${DIR}/android" -o "${DIR}/android.hrt" android)
run(1 "names.hrt: it was compiled without the package android"
  dump "${DIR}/names.hrt" --framework "${DIR}/android.hrt")
run(0 "" compile "${DIR}/names" -o "${DIR}/names.hrt" --framework "${DIR}/android.hrt")

message(STATUS "hydroid-rc writes only its own files")
file(REMOVE_RECURSE "${DIR}")
