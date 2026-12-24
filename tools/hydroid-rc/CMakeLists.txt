add_executable(hydroid-rc main.cpp)
add_executable(hydroid::rc ALIAS hydroid-rc)
target_link_libraries(hydroid-rc PRIVATE hydroid::res)
# For core/PackageImage.h, what a .hrt file has that the library tells in no header of its own, and
# core/FullPath.h.
target_include_directories(hydroid-rc PRIVATE ${PROJECT_SOURCE_DIR}/src)
# main.cpp has wmain on Windows (#87), which MSVC starts by itself and MinGW only with -municode.
if(MINGW)
  target_link_options(hydroid-rc PRIVATE -municode)
endif()
hydroid_set_warnings(hydroid-rc)
