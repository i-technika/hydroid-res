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

file(GLOB_RECURSE res CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/*)
file(CONFIGURE OUTPUT res.txt CONTENT "${res}")
add_custom_command(OUTPUT app.hrt
  COMMAND ${HYDROID_RC} compile ${CMAKE_CURRENT_SOURCE_DIR}/res -o app.hrt
    --framework ${FRAMEWORK_HRT} com.example
  DEPENDS ${res} ${CMAKE_CURRENT_BINARY_DIR}/res.txt ${HYDROID_RC} ${FRAMEWORK_HRT}
  VERBATIM)
add_custom_target(app-hrt DEPENDS app.hrt)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE hydroid::res)
target_link_options(app PRIVATE -sALLOW_MEMORY_GROWTH
  "SHELL:--preload-file \"${FRAMEWORK_HRT}@/framework.hrt\""
  "SHELL:--preload-file \"${CMAKE_CURRENT_BINARY_DIR}/app.hrt@/app.hrt\"")
set_target_properties(app PROPERTIES
  LINK_DEPENDS "${FRAMEWORK_HRT};${CMAKE_CURRENT_BINARY_DIR}/app.hrt")
add_dependencies(app app-hrt)

enable_testing()
# In the folder of app.data, where Node looks for it.
add_test(NAME app COMMAND app)
