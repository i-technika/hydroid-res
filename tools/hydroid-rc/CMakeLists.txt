add_executable(hydroid-rc main.cpp)
add_executable(hydroid::rc ALIAS hydroid-rc)
target_link_libraries(hydroid-rc PRIVATE hydroid::res)
# For core/PackageImage.h, what a .hrt file has that the library tells in no header of its own,
# core/FullPath.h and core/FileOffsetBits.h.
target_include_directories(hydroid-rc PRIVATE ${PROJECT_SOURCE_DIR}/src)
# A precompiled header of a parent project would come before core/FileOffsetBits.h (#450), also in the
# file of a unity build that has main.cpp in it.
set_source_files_properties(main.cpp PROPERTIES
  SKIP_UNITY_BUILD_INCLUSION ON
  SKIP_PRECOMPILE_HEADERS ON)
# main.cpp has wmain on Windows (#87), which MSVC starts by itself and MinGW only with -municode.
if(MINGW)
  target_link_options(hydroid-rc PRIVATE -municode)
endif()
hydroid_set_warnings(hydroid-rc)
