add_executable(hydroid-rc main.cpp Constants.cpp Shrink.cpp)
add_executable(hydroid::rc ALIAS hydroid-rc)
target_link_libraries(hydroid-rc PRIVATE hydroid::res)
# For core/PackageImage.h, what a .hrt file has that the library tells in no header of its own,
# core/Formats.h, core/FullPath.h and core/FileOffsetBits.h.
target_include_directories(hydroid-rc PRIVATE ${PROJECT_SOURCE_DIR}/src)
# A shared library keeps what is in it to itself, so hydroid-rc then has these of its own: Xid.cpp
# for Constants.cpp, and the others to open a .hrt file without the packages it names, and for
# Shrink.cpp to make one.
set(hydroid_rc_core
  ${PROJECT_SOURCE_DIR}/src/core/MappedFile.cpp
  ${PROJECT_SOURCE_DIR}/src/core/PackageImage.cpp
  ${PROJECT_SOURCE_DIR}/src/core/Xid.cpp)
get_target_property(hydroid_res_type hydroid-res TYPE)
if(hydroid_res_type STREQUAL "SHARED_LIBRARY")
  target_sources(hydroid-rc PRIVATE ${hydroid_rc_core})
endif()
# A precompiled header of a parent project would come before core/FileOffsetBits.h (#450).
set_source_files_properties(main.cpp ${PROJECT_SOURCE_DIR}/src/core/MappedFile.cpp PROPERTIES
  SKIP_PRECOMPILE_HEADERS ON)
# main.cpp has wmain on Windows (#87), which MSVC starts by itself and MinGW only with -municode.
if(MINGW)
  target_link_options(hydroid-rc PRIVATE -municode)
endif()
hydroid_set_warnings(hydroid-rc)
