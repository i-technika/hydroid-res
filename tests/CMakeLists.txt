include(GoogleTest)

add_executable(hydroid-res-tests
  Aapt2ConfigTest.cpp
  Aapt2TableTest.cpp
  Aapt2ValueTest.cpp
  CAbiTest.cpp
  CApiSpanTest.cpp
  CApiTest.cpp
  ColorStateListTest.cpp
  ComplexTest.cpp
  ConfigMatchTest.cpp
  ConfigParserTest.cpp
  ConstantsTest.cpp
  FolderMergerTest.cpp
  FontFamilyTest.cpp
  GoldenComplexTest.cpp
  GoldenFontScaleTest.cpp
  GoldenLocaleConfigTest.cpp
  GoldenMatchTest.cpp
  GoldenNoLocaleTest.cpp
  GoldenSpanTest.cpp
  GoldenStyleTest.cpp
  GoldenTreeTest.cpp
  HrtTest.cpp
  PathUtf8Test.cpp
  PluralsTest.cpp
  PublicHeaderTest.cpp
  ResourceTableTest.cpp
  ResourcesTest.cpp
  SdkBaselineTest.cpp
  ShrinkTest.cpp
  SmokeTest.cpp
  ThemeTest.cpp
  Utf8Test.cpp
  ValueParserTest.cpp
  ValueTest.cpp
  WhitespaceTest.cpp
  XmlTreeTest.cpp
  # Of the tool, for ConstantsTest.cpp and ShrinkTest.cpp, with what it takes of the library
  # (tools/hydroid-rc).
  ${PROJECT_SOURCE_DIR}/src/core/Xid.cpp
  ${PROJECT_SOURCE_DIR}/tools/hydroid-rc/Constants.cpp
  ${PROJECT_SOURCE_DIR}/tools/hydroid-rc/Shrink.cpp)
get_target_property(hydroid_res_type hydroid-res TYPE)
if(hydroid_res_type STREQUAL "SHARED_LIBRARY")
  target_sources(hydroid-res-tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/core/MappedFile.cpp
    ${PROJECT_SOURCE_DIR}/src/core/PackageImage.cpp)
endif()
# src/ for the internal headers some tests use, as core/FieldCount.h.
target_include_directories(hydroid-res-tests PRIVATE
  ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/tools/hydroid-rc)
target_link_libraries(hydroid-res-tests PRIVATE
  hydroid::res pugixml::pugixml GTest::gtest_main nlohmann_json::nlohmann_json)
# Every directory a consumer of hydroid::res includes from, for PublicHeaders.AreAscii.
set(public_include_dirs "$<JOIN:$<TARGET_PROPERTY:hydroid-res,INTERFACE_INCLUDE_DIRECTORIES>,|>")
# The Android libraries cmake/Dependencies.cmake fetched, the first over the others: none with
# HYDROID_RES_USE_SYSTEM_DEPS, which fetches nothing, and the tests of them are skipped.
list(JOIN hydroid_res_android_libraries "|" android_libraries)
target_compile_definitions(hydroid-res-tests PRIVATE
  HYDROID_AAPT2_APP_TABLE="${PROJECT_SOURCE_DIR}/golden/aapt2/app_table.txt"
  HYDROID_AAPT2_APP_TREES="${PROJECT_SOURCE_DIR}/golden/aapt2/app_trees.txt"
  HYDROID_AAPT2_CONFIGS="${PROJECT_SOURCE_DIR}/golden/aapt2/configs.tsv"
  HYDROID_AAPT2_FRAMEWORK="${PROJECT_SOURCE_DIR}/golden/aapt2/framework.tsv"
  HYDROID_AAPT2_FRAMEWORK_TREES="${PROJECT_SOURCE_DIR}/golden/aapt2/framework_trees.tsv"
  HYDROID_AAPT2_R="${PROJECT_SOURCE_DIR}/golden/aapt2/r.txt"
  HYDROID_AAPT2_SCRIPT="${PROJECT_SOURCE_DIR}/scripts/golden/gen_aapt2_values.py"
  HYDROID_AAPT2_STRINGS="${PROJECT_SOURCE_DIR}/golden/aapt2/strings.json"
  HYDROID_AAPT2_TABLE="${PROJECT_SOURCE_DIR}/golden/aapt2/table.txt"
  HYDROID_AAPT2_TABLE_CASES="${PROJECT_SOURCE_DIR}/golden/aapt2/table_cases.json"
  HYDROID_AAPT2_TABLE_TREES="${PROJECT_SOURCE_DIR}/golden/aapt2/table_trees.txt"
  HYDROID_AAPT2_VALUES="${PROJECT_SOURCE_DIR}/golden/aapt2/values.tsv"
  HYDROID_AOSP_RES_DIRS="${PROJECT_SOURCE_DIR}/golden/aosp/framework_res_dirs.txt"
  HYDROID_CONSTANTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/constants"
  HYDROID_FRAMEWORK_RES_DIR="${PROJECT_SOURCE_DIR}/framework/res"
  HYDROID_GOLDEN_APP_GRADLE="${PROJECT_SOURCE_DIR}/golden/app/build.gradle.kts"
  HYDROID_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/golden/data"
  HYDROID_GOLDEN_FONTSCALE_DIR="${PROJECT_SOURCE_DIR}/golden/fontscale/data"
  HYDROID_GOLDEN_LOCALECONFIG_DIR="${PROJECT_SOURCE_DIR}/golden/localeconfig/data"
  HYDROID_GOLDEN_LOCALECONFIG_GRADLE="${PROJECT_SOURCE_DIR}/golden/localeconfig/build.gradle.kts"
  HYDROID_GOLDEN_NOLOCALE_DIR="${PROJECT_SOURCE_DIR}/golden/nolocale/data"
  HYDROID_GOLDEN_NOLOCALE_GRADLE="${PROJECT_SOURCE_DIR}/golden/nolocale/build.gradle.kts"
  HYDROID_GOLDEN_SPANS_DIR="${PROJECT_SOURCE_DIR}/golden/spans/data"
  HYDROID_GOLDEN_SPANS_GRADLE="${PROJECT_SOURCE_DIR}/golden/spans/build.gradle.kts"
  HYDROID_GOLDEN_STYLES_DIR="${PROJECT_SOURCE_DIR}/golden/styles/data"
  HYDROID_GOLDEN_TREES_DIR="${PROJECT_SOURCE_DIR}/golden/trees/data"
  HYDROID_GOLDEN_TREES_GRADLE="${PROJECT_SOURCE_DIR}/golden/trees/build.gradle.kts"
  HYDROID_LIBRARIES_RES_DIRS="${android_libraries}"
  HYDROID_LIBRARIES_APP_RES_DIR="${PROJECT_SOURCE_DIR}/golden/libraries/src/main/res"
  HYDROID_LIBRARIES_DIR="${PROJECT_SOURCE_DIR}/golden/libraries/data"
  HYDROID_LIBRARIES_GRADLE="${PROJECT_SOURCE_DIR}/golden/libraries/build.gradle.kts"
  HYDROID_LIBRARIES_TABLE="${PROJECT_SOURCE_DIR}/golden/libraries/table.tsv"
  HYDROID_LIBRARIES_TREES="${PROJECT_SOURCE_DIR}/golden/libraries/trees.tsv"
  HYDROID_LIBRARIES_STYLEABLES="${PROJECT_SOURCE_DIR}/golden/libraries/styleables.txt"
  HYDROID_HRT_DIR="${PROJECT_SOURCE_DIR}/tests/hrt"
  HYDROID_LOCALE_SCRIPT="${PROJECT_SOURCE_DIR}/scripts/gen_locale_data.py"
  HYDROID_LOCALE_TABLES="${PROJECT_SOURCE_DIR}/src/core/LocaleDataTables.inc"
  HYDROID_LOCALECONFIG_RES_DIR="${PROJECT_SOURCE_DIR}/golden/localeconfig/src/main/res"
  HYDROID_NOLOCALE_RES_DIR="${PROJECT_SOURCE_DIR}/golden/nolocale/src/main/res"
  HYDROID_NUMERIC_QUALIFIERS="${PROJECT_SOURCE_DIR}/scripts/golden/numeric_qualifiers.tsv"
  HYDROID_PLURAL_SCRIPT="${PROJECT_SOURCE_DIR}/scripts/gen_plural_rules.py"
  HYDROID_PLURAL_TABLES="${PROJECT_SOURCE_DIR}/src/core/PluralRulesTables.inc"
  HYDROID_PROJECT_VERSION="${PROJECT_VERSION}"
  HYDROID_PUBLIC_INCLUDE_DIRS="${public_include_dirs}"
  HYDROID_README="${PROJECT_SOURCE_DIR}/README.md"
  HYDROID_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
  HYDROID_SPANS_RES_DIR="${PROJECT_SOURCE_DIR}/golden/spans/src/main/res"
  HYDROID_TABLE_RES_DIR="${PROJECT_SOURCE_DIR}/golden/table/res"
  HYDROID_TEST_RES_DIR="${PROJECT_SOURCE_DIR}/golden/app/src/main/res"
  HYDROID_TREES_RES_DIR="${PROJECT_SOURCE_DIR}/golden/trees/src/main/res"
  HYDROID_VERSION_HEADER="${PROJECT_SOURCE_DIR}/include/hydroid/res/Version.h"
  HYDROID_XID_TABLES="${PROJECT_SOURCE_DIR}/src/core/XidTables.inc")
if(HYDROID_RES_REQUIRE_LOCALE_TESTS)
  target_compile_definitions(hydroid-res-tests PRIVATE HYDROID_REQUIRE_LOCALE_TESTS)
endif()
# A build for WebAssembly makes no hydroid-rc. With one of this machine, which has 64 bits, the test
# below checks that the 32 bits of WebAssembly read its .hrt files, and make the same.
set(HYDROID_RES_HOST_RC "" CACHE FILEPATH
  "A hydroid-rc that runs here, for the tests of a build that makes none")
if(TARGET hydroid-rc)
  # For Hrt.MadeByHydroidRcAloneIsTheSame, which runs it.
  add_dependencies(hydroid-res-tests hydroid-rc)
  target_compile_definitions(hydroid-res-tests PRIVATE HYDROID_RC="$<TARGET_FILE:hydroid-rc>")
elseif(HYDROID_RES_HOST_RC)
  target_compile_definitions(hydroid-res-tests PRIVATE HYDROID_RC="${HYDROID_RES_HOST_RC}")
endif()
hydroid_set_warnings(hydroid-res-tests)

# Node takes its time to compile the tests for WebAssembly, before it lists them.
set(discovery DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
gtest_discover_tests(hydroid-res-tests ${discovery})

# The C API from a C program, which hydroid_res.h must compile in as C99 (#203).
add_executable(hydroid-res-capi-c-test CApiCTest.c)
target_link_libraries(hydroid-res-capi-c-test PRIVATE hydroid::res)
set_target_properties(hydroid-res-capi-c-test PROPERTIES
  C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
hydroid_set_warnings(hydroid-res-capi-c-test)
add_test(NAME CApi.WorksFromC
  COMMAND hydroid-res-capi-c-test ${PROJECT_SOURCE_DIR}/golden/table/res)
# The same of 1.1.0, compiled with the header of 1.1.0, as a program that is not compiled again for a
# later 1.x (#492). abi/1.1 has the files as they were then, and those beside the program are the
# ones it includes. They stay as they are: what fails here is the library.
add_executable(hydroid-res-abi-1.1-test abi/1.1/CApiCTest.c)
target_link_libraries(hydroid-res-abi-1.1-test PRIVATE hydroid::res)
set_target_properties(hydroid-res-abi-1.1-test PROPERTIES
  C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
hydroid_set_warnings(hydroid-res-abi-1.1-test)
add_test(NAME CApi.WorksFromCOf1.1
  COMMAND hydroid-res-abi-1.1-test ${PROJECT_SOURCE_DIR}/golden/table/res)
# A program of the C++ API of 1.1.0, whose source must compile with each later 1.x as it is (#495).
# Not in abi/1.1, whose headers it would include. What fails here, also to compile, is the library.
add_executable(hydroid-res-source-1.1-test source/1.1/main.cpp)
target_link_libraries(hydroid-res-source-1.1-test PRIVATE hydroid::res)
hydroid_set_warnings(hydroid-res-source-1.1-test)
add_test(NAME CMake.BuildsTheSourceOf1.1
  COMMAND hydroid-res-source-1.1-test ${PROJECT_SOURCE_DIR}/golden/table/res)

# What Resources allocates, counted by an operator new of the program's own (#240), so in a
# program of its own: hydroid-res-tests keeps the sanitizers' operator new, which checks that each
# delete is of a new. Not in the sanitizers' builds, as theirs would be replaced.
if(NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize=")
  add_executable(hydroid-res-alloc-tests ResourcesAllocTest.cpp)
  target_link_libraries(hydroid-res-alloc-tests PRIVATE hydroid::res pugixml::pugixml GTest::gtest_main)
  # A DLL has its own operator new, so the tests skip what they cannot count there.
  target_compile_definitions(hydroid-res-alloc-tests PRIVATE
    "HYDROID_SHARED_LIBRARY=$<STREQUAL:$<TARGET_PROPERTY:hydroid-res,TYPE>,SHARED_LIBRARY>")
  hydroid_set_warnings(hydroid-res-alloc-tests)
  gtest_discover_tests(hydroid-res-alloc-tests ${discovery})
endif()

# pugixml and expat are implementation details of hydroid::res, so its consumers must not see
# them (#10), nor the names they are compiled with (#434): the C test links hydroid::res alone.
add_test(NAME CMake.DependenciesStayPrivate
  COMMAND ${CMAKE_COMMAND}
    "-DCONSUMER_INCLUDES=$<JOIN:$<TARGET_PROPERTY:hydroid-res,INTERFACE_INCLUDE_DIRECTORIES>,|>"
    "-DPUGIXML_INCLUDES=$<JOIN:$<TARGET_PROPERTY:pugixml::pugixml,INTERFACE_INCLUDE_DIRECTORIES>,|>"
    "-DEXPAT_INCLUDES=$<JOIN:$<TARGET_PROPERTY:expat::expat,INTERFACE_INCLUDE_DIRECTORIES>,|>"
    "-DCONSUMER_DEFINITIONS=$<JOIN:$<TARGET_PROPERTY:hydroid-res-capi-c-test,COMPILE_DEFINITIONS>,|>"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckPrivateDeps.cmake)

# What the tests below configure another project with, as this build is made: Nested.cmake. The
# compilers and flags are of those that link hydroid-res too: the sanitizers' flags, for one.
set(nested_cache "")
foreach(variable IN ITEMS CMAKE_BUILD_TYPE CMAKE_C_COMPILER CMAKE_CXX_COMPILER CMAKE_C_FLAGS
    CMAKE_CXX_FLAGS CMAKE_EXE_LINKER_FLAGS CMAKE_MSVC_RUNTIME_LIBRARY CMAKE_OSX_ARCHITECTURES
    CMAKE_OSX_DEPLOYMENT_TARGET CMAKE_OSX_SYSROOT CMAKE_PREFIX_PATH)
  if(NOT "${${variable}}" STREQUAL "")
    string(APPEND nested_cache "set(${variable} [==[${${variable}}]==] CACHE STRING \"\")\n")
  endif()
endforeach()
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/nested-cache.cmake "${nested_cache}")
set(nested
  "-DGENERATOR=${CMAKE_GENERATOR}"
  "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
  "-DTOOLSET=${CMAKE_GENERATOR_TOOLSET}"
  "-DCACHE=${CMAKE_CURRENT_BINARY_DIR}/nested-cache.cmake")

# A project that has a pugixml and an expat of its own before it adds hydroid-res keeps them as they
# are, with their own names, and hydroid-res links those (#434, #442). These three are left out where
# the build is for another machine, as for WebAssembly: Nested.cmake hands on no toolchain file, and
# what they check is the same there.
if(NOT CMAKE_CROSSCOMPILING)
  add_test(NAME CMake.ParentKeepsItsLibraries
    COMMAND ${CMAKE_COMMAND} ${nested}
      "-DSOURCE=${PROJECT_SOURCE_DIR}"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/parent"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckParent.cmake)
  # One that installs hydroid-res has the licenses of both (#439), and the package of a shared one
  # needs none of pugixml and expat (#440).
  add_test(NAME Install.FromAParent
    COMMAND ${CMAKE_COMMAND} ${nested}
      "-DSOURCE=${PROJECT_SOURCE_DIR}"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/parent-install"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckParentInstall.cmake)
  # A library to be installed links where that of the packages does, without an option (#438).
  add_test(NAME CMake.InstalledLibraryIsAsInThePackages
    COMMAND ${CMAKE_COMMAND} ${nested}
      "-DSOURCE=${PROJECT_SOURCE_DIR}"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/defaults"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckDefaults.cmake)
endif()

# BUILD_SHARED_LIBS as hydroid-res was asked for it before the dependencies, so one that
# Dependencies.cmake failed to restore after pugixml shows up here (#12).
if(hydroid_res_fetched_pugixml)
  set(pugixml_links "$<TARGET_PROPERTY:pugixml::pugixml,INTERFACE_LINK_LIBRARIES>")
else()
  set(pugixml_links "")
endif()
if(hydroid_res_fetched_expat)
  set(expat_type "$<TARGET_PROPERTY:expat::expat,TYPE>")
else()
  set(expat_type "")
endif()
add_test(NAME CMake.LibraryTypes
  COMMAND ${CMAKE_COMMAND}
    "-DSHARED=${hydroid_res_shared_requested}"
    "-DFETCHED_PUGIXML=${hydroid_res_fetched_pugixml}"
    "-DHYDROID_RES_TYPE=$<TARGET_PROPERTY:hydroid-res,TYPE>"
    "-DPUGIXML_LINKS=${pugixml_links}"
    "-DFETCHED_EXPAT=${hydroid_res_fetched_expat}"
    "-DEXPAT_TYPE=${expat_type}"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckLibraryTypes.cmake)

# The shared library's file and soname versions come from project() too (#13).
add_test(NAME CMake.LibraryVersion
  COMMAND ${CMAKE_COMMAND}
    -DPROJECT_VERSION=${PROJECT_VERSION}
    "-DVERSION=$<TARGET_PROPERTY:hydroid-res,VERSION>"
    "-DSOVERSION=$<TARGET_PROPERTY:hydroid-res,SOVERSION>"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckLibraryVersion.cmake)

# The dependencies come from where HYDROID_RES_USE_SYSTEM_DEPS says, never silently from the
# system (#11).
set(dependency_sources "")
foreach(dep IN ITEMS pugixml::pugixml expat::expat GTest::gtest_main nlohmann_json::nlohmann_json)
  get_target_property(imported ${dep} IMPORTED)
  list(APPEND dependency_sources "${dep}=${imported}")
endforeach()
string(JOIN "|" dependency_sources ${dependency_sources})
add_test(NAME CMake.DependenciesFollowOption
  COMMAND ${CMAKE_COMMAND}
    -DUSE_SYSTEM_DEPS=${HYDROID_RES_USE_SYSTEM_DEPS}
    "-DDEPENDENCIES=${dependency_sources}"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckDependencySource.cmake)

# hydroid-rc opens a res/ folder whose path has characters outside the ANSI code page (#87).
if(TARGET hydroid-rc)
  add_test(NAME HydroidRc.DumpsUnicodePath
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-unicode-path"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcUnicodePath.cmake)
  # hydroid-rc pick prints what Android picked of the golden app under a condition (#202).
  add_test(NAME HydroidRc.PicksWhatAndroidPicked
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DRES=${PROJECT_SOURCE_DIR}/golden/app/src/main/res"
      "-DFRAMEWORK=${PROJECT_SOURCE_DIR}/framework/res"
      "-DGOLDEN=${PROJECT_SOURCE_DIR}/golden/data"
      "-DTABLE=${PROJECT_SOURCE_DIR}/golden/table/res"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcPick.cmake)
  # And, given the app's LocaleConfig, what Android picked through each lifecycle of
  # golden/localeconfig/data (#268).
  add_test(NAME HydroidRc.PicksWhatAndroidPickedWithLocaleConfig
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DRES=${PROJECT_SOURCE_DIR}/golden/localeconfig/src/main/res"
      "-DGOLDEN=${PROJECT_SOURCE_DIR}/golden/localeconfig/data"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcLocaleConfig.cmake)
  # It names what is in a framework, and follows references.
  add_test(NAME HydroidRc.FollowsReferences
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-references"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcReferences.cmake)
  # It takes the feature flags a folder names, as aapt2 does (#309).
  add_test(NAME HydroidRc.TakesFeatureFlags
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-feature-flags"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcFeatureFlags.cmake)
  # It says on stderr which strings of a folder that loads are too large for an APK (#394).
  add_test(NAME HydroidRc.TellsOfStringsTooLarge
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-too-large"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcTooLarge.cmake)
  # It prints the XML files of a folder as `aapt2 dump xmltree` does.
  add_test(NAME HydroidRc.PrintsXmlTrees
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DRES=${PROJECT_SOURCE_DIR}/golden/table/res"
      "-DFRAMEWORK=${PROJECT_SOURCE_DIR}/framework/res"
      "-DGOLDEN=${PROJECT_SOURCE_DIR}/golden/aapt2/table_trees.txt"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-xmltree"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcXmlTree.cmake)
  # It compiles a folder to a .hrt file, which it prints as the folder, and copies its files.
  add_test(NAME HydroidRc.CompilesHrtFiles
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DRES=${PROJECT_SOURCE_DIR}/golden/app/src/main/res"
      "-DFRAMEWORK=${PROJECT_SOURCE_DIR}/framework/res"
      "-DGOLDEN=${PROJECT_SOURCE_DIR}/golden/aapt2/app_table.txt"
      "-DTREES=${PROJECT_SOURCE_DIR}/golden/aapt2/app_trees.txt"
      "-DTABLE_RES=${PROJECT_SOURCE_DIR}/golden/table/res"
      "-DTABLE_GOLDEN=${PROJECT_SOURCE_DIR}/golden/aapt2/table.txt"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-hrt"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcHrt.cmake)
  # It makes a library and an app that uses it, with the packages that -I gives (#428).
  add_test(NAME HydroidRc.CompilesLibraries
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-packages"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcPackages.cmake)
  # It merges the res/ folders of the libraries of an app into its package (#470).
  add_test(NAME HydroidRc.MergesLibraries
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-libraries"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcLibraries.cmake)
  # It lists what a .hrt file names of other packages, with none of them there (#468).
  add_test(NAME HydroidRc.ListsWhatAFileNeeds
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DLATER=${CMAKE_CURRENT_SOURCE_DIR}/needs/later.hrt"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-needs"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcNeeds.cmake)
  # It makes the .hrt file of the framework smaller, and copies the files that then has (#489).
  add_test(NAME HydroidRc.ShrinksTheFramework
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-shrink"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcShrink.cmake)
  # It writes nothing but what it is asked for, also when several run at once, and says what is
  # wrong with what it is asked for (#407 to #412, #423, #424).
  add_test(NAME HydroidRc.WritesOnlyItsOwnFiles
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-writes"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcWrites.cmake)
  # It writes the constants of a package, and only where they are not there already (#463).
  add_test(NAME HydroidRc.WritesConstants
    COMMAND ${CMAKE_COMMAND}
      "-DRC=$<TARGET_FILE:hydroid-rc>"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/rc-constants"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcConstants.cmake)
  # And ends with an error, not an abort, on an argument with no UTF-8, which only Windows passes.
  if(WIN32)
    add_test(NAME HydroidRc.FailsOnNonUnicodeArgument
      COMMAND powershell -NoProfile -ExecutionPolicy Bypass
        -File ${CMAKE_CURRENT_SOURCE_DIR}/CheckRcNotUnicode.ps1 -Rc $<TARGET_FILE:hydroid-rc>)
  endif()
endif()

# The constants of hydroid-rc in a program of each language (#463): C++ here, with the compiler of the
# build, and Swift, on macOS, and C# where there is a compiler of theirs. Without one its test is left
# out, or configure fails with HYDROID_RES_REQUIRE_LANGUAGE_TESTS.

# Leaves out the test NAME for WHY, or fails.
function(leave_out_language_test name why)
  if(HYDROID_RES_REQUIRE_LANGUAGE_TESTS)
    message(FATAL_ERROR "${name}: ${why} (HYDROID_RES_REQUIRE_LANGUAGE_TESTS is ON)")
  endif()
  message(STATUS "${name}: ${why}, left out")
endfunction()

if(TARGET hydroid-rc)
  set(constants ${CMAKE_CURRENT_SOURCE_DIR}/constants)
  set(made ${CMAKE_CURRENT_BINARY_DIR}/constants)
  file(MAKE_DIRECTORY ${made})
  file(GLOB_RECURSE constants_res CONFIGURE_DEPENDS
    ${constants}/files/* ${constants}/framework/* ${constants}/res/*)
  # The files of constants are no OUTPUT, as one that is as it should be keeps its time.
  add_custom_command(OUTPUT ${made}/framework.hrt
    BYPRODUCTS ${made}/android_R.h ${made}/android_R.swift ${made}/android_R.cs
    COMMAND hydroid-rc compile ${constants}/framework -o ${made}/framework.hrt
      --r-cpp ${made}/android_R.h --r-swift ${made}/android_R.swift --r-namespace android
      --r-public android
    COMMAND hydroid-rc constants ${made}/framework.hrt
      --r-csharp ${made}/android_R.cs --r-namespace Android --r-public
    DEPENDS ${constants_res} hydroid-rc
    VERBATIM)
  add_custom_command(OUTPUT ${made}/constants.hrt
    BYPRODUCTS ${made}/R.h ${made}/R.swift ${made}/R.cs
    COMMAND hydroid-rc compile ${constants}/res -o ${made}/constants.hrt
      --framework ${made}/framework.hrt
      --r-cpp ${made}/R.h --r-swift ${made}/R.swift --r-csharp ${made}/R.cs com.example
    DEPENDS ${constants_res} ${made}/framework.hrt hydroid-rc
    VERBATIM)
  # In a namespace that has the names of what the constants are made of.
  add_custom_command(OUTPUT ${made}/files.hrt
    BYPRODUCTS ${made}/files_R.h ${made}/files_R.swift ${made}/files_R.cs
    COMMAND hydroid-rc compile ${constants}/files -o ${made}/files.hrt --package-id 0x80
      --r-cpp ${made}/files_R.h --r-swift ${made}/files_R.swift --r-csharp ${made}/files_R.cs
      --r-namespace app.std.Int.UInt32 com.example.files
    DEPENDS ${constants_res} hydroid-rc
    VERBATIM)
  add_custom_target(hydroid-res-constants ALL
    DEPENDS ${made}/framework.hrt ${made}/constants.hrt ${made}/files.hrt)

  add_executable(hydroid-res-constants-test constants/main.cpp)
  add_dependencies(hydroid-res-constants-test hydroid-res-constants)
  target_include_directories(hydroid-res-constants-test PRIVATE ${made})
  target_link_libraries(hydroid-res-constants-test PRIVATE hydroid::res)
  hydroid_set_warnings(hydroid-res-constants-test)
  add_test(NAME Constants.WorkInCpp
    COMMAND hydroid-res-constants-test
      ${made}/framework.hrt ${made}/constants.hrt ${made}/files.hrt)

  # swiftc links the library with none of the options that this build may have for it, and none of
  # the libraries it may need.
  get_target_property(type hydroid-res TYPE)
  if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    find_program(HYDROID_RES_SWIFTC swiftc DOC "The Swift compiler for Constants.WorkInSwift")
    if(NOT HYDROID_RES_SWIFTC)
      leave_out_language_test(Constants.WorkInSwift "no swiftc")
    elseif(CMAKE_CXX_FLAGS MATCHES "-fsanitize=")
      leave_out_language_test(Constants.WorkInSwift "the library has a sanitizer")
    elseif(NOT type STREQUAL "SHARED_LIBRARY" AND NOT
        (HYDROID_RES_INSTALL AND hydroid_res_fetched_pugixml AND hydroid_res_fetched_expat))
      leave_out_language_test(Constants.WorkInSwift
        "the library is static, without the pugixml and expat of its build in it")
    else()
      add_test(NAME Constants.WorkInSwift
        COMMAND ${CMAKE_COMMAND}
          "-DSWIFTC=${HYDROID_RES_SWIFTC}"
          "-DINCLUDES=$<JOIN:$<TARGET_PROPERTY:hydroid-res,INTERFACE_INCLUDE_DIRECTORIES>,|>"
          "-DLIBRARY=$<TARGET_LINKER_FILE:hydroid-res>"
          "-DSOURCE=${constants}"
          "-DMADE=${made}"
          "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/constants-swift"
          -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckConstantsSwift.cmake)
    endif()
  endif()

  find_program(HYDROID_RES_DOTNET dotnet DOC "The dotnet of a .NET SDK for Constants.WorkInCSharp")
  set(dotnet_sdks "")
  if(HYDROID_RES_DOTNET)
    # One of a runtime alone lists none.
    execute_process(COMMAND ${HYDROID_RES_DOTNET} --list-sdks
      OUTPUT_VARIABLE dotnet_sdks ERROR_QUIET)
  endif()
  if(NOT dotnet_sdks STREQUAL "")
    add_test(NAME Constants.WorkInCSharp
      COMMAND ${CMAKE_COMMAND}
        "-DDOTNET=${HYDROID_RES_DOTNET}"
        "-DRC=$<TARGET_FILE:hydroid-rc>"
        "-DSOURCE=${constants}"
        "-DMADE=${made}"
        "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/constants-csharp"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckConstantsCSharp.cmake)
  else()
    leave_out_language_test(Constants.WorkInCSharp "no .NET SDK")
  endif()
else()
  leave_out_language_test(Constants "no hydroid-rc, without HYDROID_RES_BUILD_TOOLS")
endif()

# What cmake --install writes is all that a project needs which has neither the source nor the
# build (#45): consumer/, made with find_package alone from an installed copy that was moved since.
if(HYDROID_RES_INSTALL AND TARGET hydroid-rc)
  # Installed ones are those of the whole program, so it cannot have others.
  set(own_xml "")
  if(hydroid_res_fetched_pugixml AND hydroid_res_fetched_expat)
    set(own_xml
      "-DPUGIXML=${other_pugixml_SOURCE_DIR}"
      "-DEXPAT=${other_expat_SOURCE_DIR}")
    get_target_property(type hydroid-res TYPE)
    if(type STREQUAL "STATIC_LIBRARY")
      list(APPEND own_xml "-DSTATIC_LIBRARY=$<TARGET_FILE_NAME:hydroid-res>")
    endif()
  endif()
  # A static library links into a shared one only where it has position-independent code: not where
  # one asks for none, nor in a parent project that does not ask for it (#459).
  set(module ON)
  get_target_property(type hydroid-res TYPE)
  get_target_property(pic hydroid-res POSITION_INDEPENDENT_CODE)
  if(type STREQUAL "STATIC_LIBRARY" AND NOT pic)
    set(module OFF)
  endif()
  add_test(NAME Install.IsAllAConsumerNeeds
    COMMAND ${CMAKE_COMMAND} ${nested}
      "-DBUILD=${PROJECT_BINARY_DIR}"
      "-DTOP_BUILD=${CMAKE_BINARY_DIR}"
      "-DCONFIG=$<CONFIG>"
      "-DVERSION=${PROJECT_VERSION}"
      "-DMODULE=${module}"
      "-DCONSUMER=${CMAKE_CURRENT_SOURCE_DIR}/consumer"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/install"
      ${own_xml}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckInstall.cmake)

  # find_package takes the versions and components it should (#441, #443), and the library that has
  # the C runtime of the program (#437).
  get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
  add_test(NAME Install.FindPackage
    COMMAND ${CMAKE_COMMAND} ${nested}
      "-DBUILD=${PROJECT_BINARY_DIR}"
      "-DCONFIG=$<CONFIG>"
      "-DVERSION=${PROJECT_VERSION}"
      "-DMULTI_CONFIG=${multi_config}"
      "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/find-package"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckFindPackage.cmake)
endif()

# Config.cpp's numbers are the NDK's AConfiguration, and every value of Config.h has one (#53).
# It needs an NDK: HYDROID_RES_ANDROID_NDK, which must hold one, else ANDROID_NDK_HOME,
# ANDROID_NDK_ROOT or the newest under the SDK's ndk/. Without one, or without Python, the test is
# left out, or configure fails with HYDROID_RES_REQUIRE_NDK_TESTS.
set(HYDROID_RES_ANDROID_NDK "" CACHE PATH "An Android NDK for AConfiguration.MatchesNdk")
set(ndk_candidates "$ENV{ANDROID_NDK_HOME}" "$ENV{ANDROID_NDK_ROOT}")
foreach(sdk IN ITEMS "$ENV{ANDROID_HOME}" "$ENV{ANDROID_SDK_ROOT}" "$ENV{LOCALAPPDATA}/Android/Sdk")
  file(GLOB sdk_ndks LIST_DIRECTORIES true "${sdk}/ndk/*")
  list(SORT sdk_ndks COMPARE NATURAL ORDER DESCENDING)
  list(APPEND ndk_candidates ${sdk_ndks})
endforeach()
set(ndk_header "toolchains/llvm/prebuilt/*/sysroot/usr/include/android/configuration.h")
if(HYDROID_RES_ANDROID_NDK)
  file(GLOB found "${HYDROID_RES_ANDROID_NDK}/${ndk_header}")
  if(NOT found)
    message(FATAL_ERROR "HYDROID_RES_ANDROID_NDK has no android/configuration.h: "
      "${HYDROID_RES_ANDROID_NDK}")
  endif()
endif()
set(ndk_configuration_h "")
foreach(ndk IN LISTS HYDROID_RES_ANDROID_NDK ndk_candidates)
  file(GLOB found "${ndk}/${ndk_header}")
  if(ndk AND found)
    list(GET found 0 ndk_configuration_h)
    break()
  endif()
endforeach()
# Python by its path in the tests: as the target Python3::Interpreter, a build for WebAssembly would
# run it in Node.
find_package(Python3 COMPONENTS Interpreter)
if(ndk_configuration_h AND Python3_Interpreter_FOUND)
  message(STATUS "AConfiguration.MatchesNdk: ${ndk_configuration_h}")
  add_test(NAME AConfiguration.MatchesNdk
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/check_aconfiguration.py
      ${ndk_configuration_h} ${PROJECT_SOURCE_DIR}/include/hydroid/res/Config.h
      ${PROJECT_SOURCE_DIR}/src/core/Config.cpp)
elseif(HYDROID_RES_REQUIRE_NDK_TESTS)
  message(FATAL_ERROR "AConfiguration.MatchesNdk needs an NDK and Python "
    "(HYDROID_RES_REQUIRE_NDK_TESTS is ON); set HYDROID_RES_ANDROID_NDK")
else()
  message(STATUS "AConfiguration.MatchesNdk: no NDK or no Python, left out")
endif()

# Package.swift names the files of the release of this version, and the example of README.md its tag.
add_test(NAME CMake.SwiftPackageVersion
  COMMAND ${CMAKE_COMMAND}
    -DPROJECT_VERSION=${PROJECT_VERSION}
    -DPACKAGE=${PROJECT_SOURCE_DIR}/Package.swift
    -DREADME=${PROJECT_SOURCE_DIR}/README.md
    -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckSwiftPackage.cmake)
# Whether its checksums are of the files to release is for scripts/package/check_release.py to say,
# which is run before the tag. This runs it on files made up here.
if(Python3_Interpreter_FOUND)
  add_test(NAME Package.ReleaseIsChecked
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_release_test.py)
endif()
# What Xcode runs to compile a res/ folder removes the folder it made before, and no more.
if(Python3_Interpreter_FOUND AND CMAKE_HOST_UNIX)
  add_test(NAME Package.XcodeBuildRemovesOnlyItsOwn
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/hydroid_res_build_test.py)
endif()
