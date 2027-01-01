add_library(hydroid-res
  core/Cam16.cpp
  core/ColorStateList.cpp
  core/Complex.cpp
  core/Config.cpp
  core/ConfigMatch.cpp
  core/ConfigParser.cpp
  core/FeatureFlags.cpp
  core/FolderMerger.cpp
  core/FontFamily.cpp
  core/FontScaleConverter.cpp
  core/LocaleConfig.cpp
  core/LocaleData.cpp
  core/MappedFile.cpp
  core/PackageImage.cpp
  core/PluralRules.cpp
  core/ResScanner.cpp
  core/ResourceTable.cpp
  core/Resources.cpp
  core/TableBuilder.cpp
  core/TableDump.cpp
  core/Theme.cpp
  core/Value.cpp
  core/ValueParser.cpp
  core/ValuesParser.cpp
  core/Version.cpp
  core/Xid.cpp
  core/Xml.cpp
  core/XmlTree.cpp
  capi/hydroid_res.cpp)
add_library(hydroid::res ALIAS hydroid-res)

# The version is project() alone (#13): the headers get it from VersionNumber.h, generated next
# to them in the build tree, and version() from those headers. VersionNumber.h and the SOVERSION
# below need major.minor.patch, each a C integer literal (#44 review).
if(NOT PROJECT_VERSION MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$")
  message(FATAL_ERROR "project() VERSION must be major.minor.patch, not '${PROJECT_VERSION}'")
endif()
set(hydroid_res_generated_include ${PROJECT_BINARY_DIR}/include)
configure_file(${PROJECT_SOURCE_DIR}/cmake/VersionNumber.h.in
  ${hydroid_res_generated_include}/hydroid/res/VersionNumber.h @ONLY)

target_include_directories(hydroid-res
  PUBLIC  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
          $<BUILD_INTERFACE:${hydroid_res_generated_include}>
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(hydroid-res PUBLIC cxx_std_17)
# Its floats round after each step, as Java's do: GCC, and Clang on arm64, may fuse a product and a
# sum into one otherwise, and so may clang-cl with /arch:AVX2 (#382), for which MSVC is true too and
# which takes Clang's own options behind /clang:. MSVC's cl does not unless asked to, since Visual
# Studio 2022: that of 2019 may on arm64.
# ColorStateList.KeepsTheFloatsOfJava and GoldenFontScale fail where they are fused.
if(NOT MSVC)
  set(hydroid_res_no_fusing -ffp-contract=off)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  set(hydroid_res_no_fusing /clang:-ffp-contract=off)
else()
  set(hydroid_res_no_fusing "")
endif()
if(hydroid_res_no_fusing)
  set_source_files_properties(core/Cam16.cpp core/ColorStateList.cpp core/FontScaleConverter.cpp
    PROPERTIES COMPILE_OPTIONS ${hydroid_res_no_fusing})
endif()
# These include core/FileOffsetBits.h before all else, and a parent project may ask for a precompiled
# header, which would put others before it (#450).
set_source_files_properties(core/MappedFile.cpp core/ResScanner.cpp PROPERTIES
  SKIP_PRECOMPILE_HEADERS ON)

# Static or shared as BUILD_SHARED_LIBS says (#12). Only what include/ marks HYDROID_RES_API is
# exported: hidden visibility makes that so on Linux and macOS too, so a missing mark fails the
# link there as it does on Windows.
get_target_property(hydroid_res_type hydroid-res TYPE)
if(hydroid_res_type STREQUAL "SHARED_LIBRARY")
  target_compile_definitions(hydroid-res PUBLIC HYDROID_RES_SHARED PRIVATE HYDROID_RES_BUILDING)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Nor the templates of the C++ library, which hidden visibility does not hide (#474).
    set(hydroid_res_exports ${CMAKE_CURRENT_SOURCE_DIR}/exports.map)
    target_link_options(hydroid-res PRIVATE "LINKER:--version-script=${hydroid_res_exports}")
    set_property(TARGET hydroid-res APPEND PROPERTY LINK_DEPENDS ${hydroid_res_exports})
  endif()
endif()

# A static library only names what it links, which whoever links it then needs. One that is to be
# installed holds the objects of the pugixml and expat fetched for it instead, so that it is the
# only file to link (#45), under names that clash with no other pugixml or expat
# (cmake/Dependencies.cmake). Installed ones are linked, and the CMake package looks for them again
# (cmake/Install.cmake).
if(HYDROID_RES_INSTALL AND hydroid_res_type STREQUAL "STATIC_LIBRARY"
   AND hydroid_res_fetched_pugixml AND hydroid_res_fetched_expat)
  foreach(dep IN ITEMS pugixml-static expat)
    target_sources(hydroid-res PRIVATE $<TARGET_OBJECTS:${dep}>)
    add_dependencies(hydroid-res ${dep})
    target_include_directories(hydroid-res SYSTEM PRIVATE
      $<TARGET_PROPERTY:${dep},INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_definitions(hydroid-res PRIVATE
      $<TARGET_PROPERTY:${dep},INTERFACE_COMPILE_DEFINITIONS>)
  endforeach()
else()
  target_link_libraries(hydroid-res PRIVATE pugixml::pugixml expat::expat)
endif()
set_target_properties(hydroid-res PROPERTIES
  C_VISIBILITY_PRESET hidden
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)

# One that is to be installed links into a shared library too, and with MSVC, where Debug and
# Release do not link with each other, one folder can have both, under names of their own (#438).
# CMAKE_POSITION_INDEPENDENT_CODE and CMAKE_DEBUG_POSTFIX, where they are given, count instead, and a
# parent project decides for its libraries.
if(PROJECT_IS_TOP_LEVEL AND HYDROID_RES_INSTALL)
  if(NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
    set_target_properties(hydroid-res PROPERTIES POSITION_INDEPENDENT_CODE ON)
  endif()
  if(MSVC AND NOT DEFINED CMAKE_DEBUG_POSTFIX)
    set_target_properties(hydroid-res PROPERTIES DEBUG_POSTFIX d)
  endif()
endif()

# The shared library's file version, and the ABI version in its soname (#13). That is major.minor
# (libhydroid-res.so.1.0), after 1.0 too: a minor release keeps the C API's ABI, but not that of the
# C++ API, which the same file has (#102).
set_target_properties(hydroid-res PROPERTIES
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR})
hydroid_set_warnings(hydroid-res)
