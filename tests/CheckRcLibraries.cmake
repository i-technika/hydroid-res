# Fails unless hydroid-rc merges the res/ folders of --library into the package of an app, the first
# over those after it and the folder of the app over all, copies the files of each, writes constants
# of all, and writes into none (#470). RC is hydroid-rc and DIR a folder of the build tree to write in, both from
# tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
file(WRITE "${DIR}/app/values/v.xml" "<resources>
  <string name=\"app\">@string/high</string><string name=\"all\">app</string>
</resources>\n")
file(WRITE "${DIR}/high/values/v.xml" "<resources>
  <string name=\"all\">high</string><string name=\"both\">high</string>
  <string name=\"high\">high</string>
</resources>\n")
file(WRITE "${DIR}/low/values/v.xml" "<resources>
  <string name=\"all\">low</string><string name=\"both\">low</string>
</resources>\n")
foreach(folder IN ITEMS app high low)
  file(WRITE "${DIR}/${folder}/raw/${folder}.txt" "${folder}")
endforeach()
foreach(folder IN ITEMS high low)
  file(WRITE "${DIR}/${folder}/raw/both.txt" "${folder}")
endforeach()

# Fails unless hydroid-rc, with the arguments after CODE and WHY, ends with CODE, and with what
# matches WHY on stderr, which is nothing where that is "". Sets out to what it prints.
function(run code why)
  execute_process(COMMAND "${RC}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT result EQUAL code OR NOT err MATCHES "${why}" OR (why STREQUAL "" AND NOT err STREQUAL ""))
    message(FATAL_ERROR "hydroid-rc ${ARGN} ends with ${result}, not ${code} and \"${why}\":\n"
      "${out}${err}")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

set(libraries --library "${DIR}/high" --library "${DIR}/low")
set(expected "Package name=com.app id=7f
  type raw id=01 entryCount=4
    resource 0x7f010000 raw/app
      () (file) res/raw/app.txt
    resource 0x7f010001 raw/both
      () (file) res/raw/both.txt
    resource 0x7f010002 raw/high
      () (file) res/raw/high.txt
    resource 0x7f010003 raw/low
      () (file) res/raw/low.txt
  type string id=02 entryCount=4
    resource 0x7f020000 string/all
      () \"app\"
    resource 0x7f020001 string/app
      () @string/high
    resource 0x7f020002 string/both
      () \"high\"
    resource 0x7f020003 string/high
      () \"high\"
")
run(0 "" compile "${DIR}/app" -o "${DIR}/app.hrt" --files "${DIR}/files" ${libraries} com.app)
foreach(arguments IN ITEMS "${DIR}/app.hrt" "${DIR}/app;${libraries};com.app")
  run(0 "" dump ${arguments})
  if(NOT out STREQUAL expected)
    message(FATAL_ERROR "hydroid-rc dump ${arguments} prints:\n${out}not:\n${expected}")
  endif()
endforeach()
foreach(file IN ITEMS app=app both=high high=high low=low)
  string(REPLACE "=" ";" file "${file}")
  list(GET file 0 name)
  list(GET file 1 from)
  file(READ "${DIR}/files/res/raw/${name}.txt" text)
  if(NOT text STREQUAL from)
    message(FATAL_ERROR "--files copies raw/${name}.txt of ${text}, not of ${from}")
  endif()
endforeach()

# The constants of the one package, written with it or alone, have what each folder has.
run(0 "" compile "${DIR}/app" -o "${DIR}/app.hrt" ${libraries} --r-cpp "${DIR}/with.h" com.app)
run(0 "" constants "${DIR}/app" ${libraries} --r-cpp "${DIR}/alone.h" com.app)
foreach(file IN ITEMS with.h alone.h)
  file(READ "${DIR}/${file}" text)
  foreach(constant IN ITEMS "low = 0x7f010003" "app = 0x7f020001" "high = 0x7f020003")
    string(FIND "${text}" " ${constant};" at)
    if(at EQUAL -1)
      message(FATAL_ERROR "${file} has no ${constant}:\n${text}")
    endif()
  endforeach()
endforeach()

set(no "${DIR}/no.hrt")
run(1 "^error: [^\n]*no.hrt: the .hrt file would be put in the folder of --library: give -o another"
  compile "${DIR}/app" -o "${DIR}/low/no.hrt" ${libraries} com.app)
set(would "^error: [^\n]*R.h: the file of constants would be put in the folder of --library: give")
run(1 "${would} --r-cpp another\n$"
  compile "${DIR}/app" -o "${no}" --r-cpp "${DIR}/low/raw/R.h" ${libraries} com.app)
run(1 "${would} --r-swift another\n$"
  constants "${DIR}/app" --r-swift "${DIR}/high/R.h" ${libraries} com.app)
run(1 "the files would be copied into the folder of --library: give --files another"
  compile "${DIR}/app" -o "${no}" --files "${DIR}/high" ${libraries} com.app)
run(1 "^error: a .hrt file has its package, [^\n]*libraries in it\n$"
  dump "${DIR}/app.hrt" ${libraries})
run(1 "^error: the package android is loaded with no libraries\n$"
  compile "${DIR}/app" -o "${no}" ${libraries} android)
run(1 "^error: [^\n]*gone: not a folder\n" compile "${DIR}/app" -o "${no}" --library "${DIR}/gone")
run(1 "^error: [^\n]*low: the folder is given twice as a library\n$"
  compile "${DIR}/app" -o "${no}" ${libraries} --library "${DIR}/high/../low")
# The file of a library is named in its errors.
file(WRITE "${DIR}/broken/values/v.xml" "<resources>\n<string name=\"s\">@string/t</string></resources>")
run(1 "^error: [^\n]*broken.values.v.xml:2: [^\n]*string/t"
  compile "${DIR}/app" -o "${no}" ${libraries} --library "${DIR}/broken")
run(2 "^usage:" compile "${DIR}/app" -o "${no}" --library)
foreach(file IN ITEMS no.hrt low/no.hrt low/raw/R.h high/R.h)
  if(EXISTS "${DIR}/${file}")
    message(FATAL_ERROR "hydroid-rc that fails writes ${file}")
  endif()
endforeach()
message(STATUS "hydroid-rc merges the folders of libraries into an app")
file(REMOVE_RECURSE "${DIR}")
