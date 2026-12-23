# Fails unless hydroid-rc makes a library, of an id of its own, and an app that names what is in it,
# and prints either with the packages that -I gives it, and unless what is wrong with an id or a
# package is an error that says so (#428). RC is hydroid-rc and DIR a folder of the build tree to
# write in, both from tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
# As the first of Android's android.R.attr.
file(WRITE "${DIR}/framework/values/v.xml" "<resources>
  <public type=\"attr\" name=\"theme\" id=\"0x01010000\"/>
  <attr name=\"theme\" format=\"reference\"/>
  <public type=\"attr\" name=\"label\" id=\"0x01010001\"/>
  <attr name=\"label\" format=\"string\"/>
  <public type=\"color\" name=\"white\"/><color name=\"white\">#ffffffff</color>
</resources>\n")
file(WRITE "${DIR}/lib/values/v.xml" "<resources>
  <public type=\"color\" name=\"c\"/><color name=\"c\">@android:color/white</color>
  <color name=\"hidden\">#123456</color>
  <public type=\"attr\" name=\"tint\"/><attr name=\"tint\" format=\"color\"/>
</resources>\n")
file(WRITE "${DIR}/lib/values-land/v.xml"
  "<resources><color name=\"c\">@color/hidden</color></resources>\n")
file(WRITE "${DIR}/app/values/v.xml" "<resources>
  <color name=\"a\">@com.lib:color/c</color><color name=\"b\">@*com.lib:color/hidden</color>
</resources>\n")
file(WRITE "${DIR}/app/xml/x.xml" "<V xmlns:android=\"http://schemas.android.com/apk/res/android\"
  xmlns:lib=\"http://schemas.android.com/apk/res/com.lib\"
  android:label=\"l\" lib:tint=\"@color/a\"/>\n")
file(WRITE "${DIR}/alone/values/v.xml" "<resources><string name=\"s\">x</string></resources>\n")

# Fails unless hydroid-rc, with the arguments after EXPECTED, prints EXPECTED and nothing on stderr.
function(check expected)
  execute_process(COMMAND "${RC}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT result EQUAL 0 OR NOT err STREQUAL "" OR NOT out STREQUAL expected)
    message(FATAL_ERROR "hydroid-rc ${ARGN} ends with ${result}:\n${out}${err}not:\n${expected}")
  endif()
endfunction()

# Fails unless it ends with CODE, prints nothing on stdout, and on stderr what matches WHY.
function(fails code why)
  execute_process(COMMAND "${RC}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT result EQUAL code OR NOT out STREQUAL "" OR NOT err MATCHES "${why}")
    message(FATAL_ERROR "hydroid-rc ${ARGN} ends with ${result}, not ${code} and \"${why}\":\n"
      "${out}${err}")
  endif()
endfunction()

set(fw "${DIR}/fw.hrt")
set(lib "${DIR}/lib.hrt")
set(app "${DIR}/app.hrt")
set(no "${DIR}/no.hrt")

# The folder of a library has nothing that says of what package it is, and of what id. It is not
# taken for the framework, also where all would load.
set(folder "^error: [^\n]*alone: not loaded as the framework, which -I takes a folder for: ")
fails(1 "${folder}" compile "${DIR}/alone" -o "${no}" -I "${DIR}/alone")
fails(1 "${folder}" dump "${DIR}/alone" -I "${DIR}/alone")

check("" compile "${DIR}/framework" -o "${fw}" android)
check("" compile "${DIR}/lib" -o "${lib}" --package-id 0x80 -I "${fw}" com.lib)
check("" compile "${DIR}/app" -o "${app}" -I "${fw}" -I "${lib}" com.app)

# As aapt2 37.0.0 dumps the APKs it links of the same, but that it writes a line
# DynamicRefTable before the package of the id 80.
set(lib_table "Package name=com.lib id=80
  type attr id=01 entryCount=1
    resource 0x80010000 attr/tint PUBLIC
      () (attr) type=color
  type color id=02 entryCount=2
    resource 0x80020000 color/c PUBLIC
      () @0x01020000
      (land) @color/hidden
    resource 0x80020001 color/hidden
      () #ff123456
")
set(app_table "Package name=com.app id=7f
  type color id=01 entryCount=2
    resource 0x7f010000 color/a
      () @0x80020000
    resource 0x7f010001 color/b
      () @0x80020001
  type xml id=02 entryCount=1
    resource 0x7f020000 xml/x
      () (file) res/xml/x.xml type=XML
")
# From the .hrt file and from the folder, with the framework by either option and in either form.
foreach(with IN ITEMS "-I;${fw}" "-I;${DIR}/framework" "--framework;${fw}"
    "--framework;${DIR}/framework")
  check("${lib_table}" dump "${lib}" ${with})
  check("${lib_table}" dump "${DIR}/lib" ${with} --package-id 0x80 com.lib)
  check("${app_table}" dump "${app}" ${with} -I "${lib}")
  check("${app_table}" dump "${DIR}/app" ${with} -I "${lib}" com.app)
endforeach()
# That of --framework is loaded first, wherever it is written.
check("${app_table}" dump "${app}" -I "${lib}" --framework "${fw}")
foreach(device IN ITEMS port land)
  if(device STREQUAL "port")
    set(picked "() #ffffffff")
  else()
    set(picked "() #ff123456")
  endif()
  set(expected "locale ()
resource 0x7f010000 color/a () @0x80020000 -> ${picked}
resource 0x7f010001 color/b () @0x80020001 -> () #ff123456
resource 0x7f020000 xml/x () (file) res/xml/x.xml type=XML
")
  check("${expected}" pick "${app}" ${device} -I "${fw}" -I "${lib}" --resolve)
  check("${expected}" pick "${DIR}/app" ${device} --resolve -I "${fw}" -I "${lib}" com.app)
endforeach()
execute_process(COMMAND "${RC}" xmltree "${app}" -I "${fw}" -I "${lib}" OUTPUT_VARIABLE tree)
if(NOT tree MATCHES "com.lib:tint\\(0x80010000\\)=@0x7f010000")
  message(FATAL_ERROR "hydroid-rc xmltree of an app with a library prints:\n${tree}")
endif()
check("${tree}" xmltree "${DIR}/app" -I "${fw}" -I "${lib}" com.app)
execute_process(
  COMMAND "${RC}" xmltree "${DIR}/app" -I "${fw}" -I "${lib}" --package-id 0xff com.app
  OUTPUT_VARIABLE tree)
if(NOT tree MATCHES "=@0xff010000")
  message(FATAL_ERROR "hydroid-rc xmltree --package-id prints:\n${tree}")
endif()

# The ids that aapt2 takes, and those it does not.
foreach(id IN ITEMS 0x80 128 0x080 0x7f=7f 127=7f 0xff=ff 0200=c8)
  set(hex 80)
  if(id MATCHES "^(.+)=(.+)$")
    set(id "${CMAKE_MATCH_1}")
    set(hex "${CMAKE_MATCH_2}")
  endif()
  set(expected "Package name=com.example id=${hex}
  type string id=01 entryCount=1
    resource 0x${hex}010000 string/s
      () \"x\"
")
  check("${expected}" dump "${DIR}/alone" --package-id ${id})
  check("locale ()\nresource 0x${hex}010000 string/s () \"x\"\n"
    pick "${DIR}/alone" port --package-id ${id})
endforeach()
foreach(id IN ITEMS 0 0x00 1 0x01 0x02 0x7e 0x100 0xffffffff)
  fails(1 "^error: invalid package id ${id}: it must be from 0x7f to 0xff\n$"
    compile "${DIR}/alone" -o "${no}" --package-id ${id})
endforeach()
foreach(id IN ITEMS abc 80h 0X80 0x 0x8g 0x100000080 4294967424)
  fails(1 "^error: package id '${id}' is not a valid integer\n$"
    compile "${DIR}/alone" -o "${no}" --package-id ${id})
endforeach()
fails(1 "^error: the package android is loaded with its own package id\n$"
  compile "${DIR}/framework" -o "${no}" --package-id 0x80 android)
fails(1 "^error: a .hrt file has its package, package id, "
  dump "${lib}" -I "${fw}" --package-id 0x80)

# Two packages of one name or id, which aapt2 takes and then mixes up.
set(there "com.lib with the package id 0x80 is already loaded\n$")
fails(1 "^error: cannot load com.app with the package id 0x80: ${there}"
  compile "${DIR}/alone" -o "${no}" -I "${fw}" -I "${lib}" --package-id 0x80 com.app)
fails(1 "^error: cannot load com.lib with the package id 0x7f: ${there}"
  compile "${DIR}/alone" -o "${no}" -I "${fw}" -I "${lib}" com.lib)
fails(1 "^error: [^\n]*lib.hrt: cannot load com.lib with the package id 0x80: ${there}"
  compile "${DIR}/alone" -o "${no}" -I "${fw}" -I "${lib}" -I "${lib}")
fails(1 "^error: [^\n]*fw.hrt: cannot load android with the package id 0x01: android with "
  compile "${DIR}/alone" -o "${no}" --framework "${DIR}/framework" -I "${fw}")

# One that is not there, or comes after what names something of it.
fails(1 "v.xml:2: [^\n]*com.lib" compile "${DIR}/app" -o "${no}" -I "${fw}" com.app)
fails(1 "lib.hrt: it was compiled with the package android, which must be loaded before it"
  compile "${DIR}/app" -o "${no}" -I "${lib}" -I "${fw}" com.app)
fails(1 "app.hrt: it was compiled with the package com.lib, which must be loaded before it"
  dump "${app}" -I "${fw}")
fails(1 "missing.hrt: cannot read the file" compile "${DIR}/app" -o "${no}" -I "${DIR}/missing.hrt")
fails(1 "^error: [^\n]*missing: not a folder\n$"
  compile "${DIR}/app" -o "${no}" -I "${DIR}/missing")
fails(1 "^error: [^\n]*missing: not a folder\n$"
  compile "${DIR}/app" -o "${no}" -I "${fw}" -I "${DIR}/missing")

# A folder beside a framework, be it another or that of a library, is told of in one line, and what
# to do with that of a library before what keeps it from being the framework.
set(folder "-I takes a folder for the framework alone, and the package android is already loaded: ")
fails(1 "^error: [^\n]*/lib: ${folder}[^\n]*\n$"
  compile "${DIR}/app" -o "${no}" -I "${fw}" -I "${DIR}/lib" com.app)
fails(1 "^error: [^\n]*/framework: ${folder}[^\n]*\n$"
  compile "${DIR}/app" -o "${no}" --framework "${fw}" -I "${DIR}/framework" com.app)
fails(1 "^error: [^\n]*/lib: not loaded as the framework, [^\n]*\nerror: [^\n]*color/white"
  compile "${DIR}/app" -o "${no}" -I "${DIR}/lib" -I "${fw}" com.app)

foreach(arguments IN ITEMS "-I" "--package-id" "-I;--resolve" "--package-id;-1"
    "--package-id;0x80;--package-id;0x81" "-I${fw}")
  fails(2 "^usage:" compile "${DIR}/alone" -o "${no}" ${arguments})
  fails(2 "^usage:" dump "${DIR}/alone" ${arguments})
  fails(2 "^usage:" xmltree "${DIR}/alone" ${arguments})
  fails(2 "^usage:" pick "${DIR}/alone" port ${arguments})
endforeach()
if(EXISTS "${no}")
  message(FATAL_ERROR "hydroid-rc compile that fails writes a .hrt file")
endif()
message(STATUS "hydroid-rc compiles libraries, and apps with them")
file(REMOVE_RECURSE "${DIR}")
