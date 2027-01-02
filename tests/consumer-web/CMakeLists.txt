# A web project, which has hydroid-res as source and is built with Emscripten. CI's core (WebAssembly)
# job builds it and runs it in Node, and it shows what README.md says ("In a web project").
cmake_minimum_required(VERSION 3.24)
project(hydroid-res-consumer-web LANGUAGES C CXX)

# Before hydroid-res is added, as it is to be compiled with this too.
add_compile_options(-fwasm-exceptions)
add_link_options(-fwasm-exceptions)

include(FetchContent)
FetchContent_Declare(hydroid-res SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../..)
FetchContent_MakeAvailable(hydroid-res)

# Both made for, or by, the machine that builds this, not by Emscripten.
set(HYDROID_RC "" CACHE FILEPATH "The hydroid-rc of this machine")
set(FRAMEWORK_HRT "" CACHE FILEPATH "The framework.hrt of the same version")

# What an app may name of the framework: 2 MB of its 22.
add_custom_command(OUTPUT framework.hrt
  COMMAND ${HYDROID_RC} shrink ${FRAMEWORK_HRT} -o framework.hrt
  DEPENDS ${HYDROID_RC} ${FRAMEWORK_HRT}
  VERBATIM)
file(GLOB_RECURSE res CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/*)
file(CONFIGURE OUTPUT res.txt CONTENT "${res}")
add_custom_command(OUTPUT app.hrt
  COMMAND ${HYDROID_RC} compile ${CMAKE_CURRENT_SOURCE_DIR}/res -o app.hrt
    --framework framework.hrt com.example
  DEPENDS ${res} ${CMAKE_CURRENT_BINARY_DIR}/res.txt ${HYDROID_RC}
    ${CMAKE_CURRENT_BINARY_DIR}/framework.hrt
  VERBATIM)
add_custom_target(app-hrt DEPENDS app.hrt)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE hydroid::res)
target_link_options(app PRIVATE -sALLOW_MEMORY_GROWTH
  "SHELL:--preload-file \"${CMAKE_CURRENT_BINARY_DIR}/framework.hrt@/framework.hrt\""
  "SHELL:--preload-file \"${CMAKE_CURRENT_BINARY_DIR}/app.hrt@/app.hrt\"")
set_target_properties(app PROPERTIES
  LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/framework.hrt;${CMAKE_CURRENT_BINARY_DIR}/app.hrt")
add_dependencies(app app-hrt)

# The same of .hrt files that it downloads, for JavaScript to call: without a main(), and with one.
add_executable(fetched fetched.cpp)
target_link_options(fetched PRIVATE --no-entry -sEXPORTED_FUNCTIONS=_malloc,_free)
add_executable(fetched-main fetched.cpp fetched_main.cpp)
target_link_options(fetched-main PRIVATE -sEXPORTED_FUNCTIONS=_main,_malloc,_free)
foreach(program fetched fetched-main)
  target_link_libraries(${program} PRIVATE hydroid::res)
  target_link_options(${program} PRIVATE -sALLOW_MEMORY_GROWTH -sMODULARIZE
    -sEXPORT_NAME=createApp -sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString)
endforeach()
# With the whole framework: fetched_test.js looks whether the memory has room for two of it, which
# the smaller one always leaves, as a program starts with 16 MB.
add_custom_command(OUTPUT app-of-whole.hrt
  COMMAND ${HYDROID_RC} compile ${CMAKE_CURRENT_SOURCE_DIR}/res -o app-of-whole.hrt
    --framework ${FRAMEWORK_HRT} com.example
  DEPENDS ${res} ${CMAKE_CURRENT_BINARY_DIR}/res.txt ${HYDROID_RC} ${FRAMEWORK_HRT}
  VERBATIM)
add_custom_target(app-of-whole-hrt ALL DEPENDS app-of-whole.hrt)

enable_testing()
# In the folder of app.data, where Node looks for it.
add_test(NAME app COMMAND app)
add_test(NAME fetched COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR}
  ${CMAKE_CURRENT_SOURCE_DIR}/fetched_test.js $<TARGET_FILE:fetched>
  ${FRAMEWORK_HRT} ${CMAKE_CURRENT_BINARY_DIR}/app-of-whole.hrt)
add_test(NAME fetched-main COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR}
  ${CMAKE_CURRENT_SOURCE_DIR}/fetched_test.js $<TARGET_FILE:fetched-main>
  ${FRAMEWORK_HRT} ${CMAKE_CURRENT_BINARY_DIR}/app-of-whole.hrt "main() ran")
