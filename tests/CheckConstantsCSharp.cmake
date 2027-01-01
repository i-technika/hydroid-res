# Fails unless constants/Program.cs compiles with the C# constants of hydroid-rc, without a warning,
# and finds in them the ids that `hydroid-rc dump` prints. DOTNET is the dotnet of a .NET SDK, RC
# hydroid-rc, SOURCE the folder constants/, MADE the folder with what hydroid-rc made of it, and DIR a
# folder of the build tree to write in, all from tests/CMakeLists.txt.

file(REMOVE_RECURSE "${DIR}")
# The project takes every .cs file beside it, and writes there too.
file(COPY "${SOURCE}/Program.cs" "${MADE}/R.cs" "${MADE}/android_R.cs" "${MADE}/files_R.cs"
  DESTINATION "${DIR}")
set(ENV{DOTNET_CLI_TELEMETRY_OPTOUT} 1)
set(ENV{DOTNET_NOLOGO} 1)

foreach(package IN ITEMS constants files)
  execute_process(COMMAND "${RC}" dump "${MADE}/${package}.hrt" --framework "${MADE}/framework.hrt"
    OUTPUT_FILE "${DIR}/${package}.txt" RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "hydroid-rc dump of ${package}.hrt ends with ${result}")
  endif()
endforeach()

execute_process(COMMAND "${DOTNET}" --version WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE result OUTPUT_VARIABLE version ERROR_VARIABLE err)
if(NOT result EQUAL 0 OR NOT version MATCHES "^([0-9]+\\.[0-9]+)\\.")
  message(FATAL_ERROR "dotnet --version ends with ${result}: ${version}${err}")
endif()
set(TARGET_FRAMEWORK "net${CMAKE_MATCH_1}")
configure_file("${SOURCE}/constants.csproj" "${DIR}/constants.csproj" @ONLY)
# With no server left running, which would keep the test from ending.
execute_process(
  COMMAND "${DOTNET}" build constants.csproj -o out -nodeReuse:false -p:UseSharedCompilation=false
  WORKING_DIRECTORY "${DIR}" RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "The constants do not compile in C#:\n${out}")
endif()
execute_process(COMMAND "${DOTNET}" out/constants.dll constants.txt files.txt
  WORKING_DIRECTORY "${DIR}" RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "The constants of C# are not those of the .hrt file (${result}):\n${out}")
endif()
