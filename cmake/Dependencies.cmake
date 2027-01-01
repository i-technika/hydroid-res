include(FetchContent)

# Every dependency is fetched at a pinned version, so what is installed on the machine never
# changes the build (#11). HYDROID_RES_USE_SYSTEM_DEPS uses installed packages instead, but only
# at exactly those versions, and fails rather than falling back to a fetch.
option(HYDROID_RES_USE_SYSTEM_DEPS
  "Use installed pugixml, expat, GoogleTest and nlohmann/json, at exactly the pinned versions" OFF)

if(NOT HYDROID_RES_USE_SYSTEM_DEPS)
  # FETCHCONTENT_TRY_FIND_PACKAGE_MODE=ALWAYS would otherwise find_package() any version.
  set(FETCHCONTENT_TRY_FIND_PACKAGE_MODE NEVER)
endif()

# pugixml: the tree the core keeps of what expat reads of an XML file (#104). expat: aapt2's XML
# parser, which decides what is well-formed XML (#78) and reads it (#104).
if(HYDROID_RES_USE_SYSTEM_DEPS)
  find_package(pugixml 1.14 EXACT REQUIRED CONFIG)
  find_package(expat 2.7.1 EXACT REQUIRED CONFIG)
  set(hydroid_res_fetched_pugixml OFF)
  set(hydroid_res_fetched_expat OFF)
else()
  # No such SOURCE_SUBDIR: FetchContent_MakeAvailable only fetches them, and add_subdirectory is
  # below.
  FetchContent_Declare(pugixml
    GIT_REPOSITORY https://github.com/zeux/pugixml.git
    GIT_TAG        v1.14
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  hydroid-res-adds-it)
  FetchContent_Declare(expat
    URL      https://github.com/libexpat/libexpat/releases/download/R_2_7_1/expat-2.7.1.tar.xz
    URL_HASH SHA256=354552544b8f99012e5062f7d570ec77f14b412a3ff5c7d8d0dae62c0d217c30
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR hydroid-res-adds-it)

  # Makes a dependency that a parent project only declared, or fetches that above. The options that
  # nobody set are as for those that hydroid-res adds below, static and nothing but the library, and
  # they are set for this call alone.
  function(hydroid_res_make_available dep)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    foreach(option IN ITEMS BUILD_SHARED_LIBS PUGIXML_BUILD_TESTS PUGIXML_INSTALL
        EXPAT_BUILD_TOOLS EXPAT_BUILD_EXAMPLES EXPAT_BUILD_TESTS EXPAT_BUILD_DOCS
        EXPAT_BUILD_PKGCONFIG EXPAT_ENABLE_INSTALL)
      if(NOT DEFINED ${option})
        set(${option} OFF)
      endif()
    endforeach()
    if(NOT DEFINED EXPAT_SHARED_LIBS)
      set(EXPAT_SHARED_LIBS "${BUILD_SHARED_LIBS}")
    endif()
    # For a static one to link into a shared library, as pugixml sets itself.
    if(NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
      set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    endif()
    get_property(before DIRECTORY PROPERTY SUBDIRECTORIES)
    FetchContent_MakeAvailable(${dep})
    # pugixml has no PUGIXML_INSTALL before 1.15, so its folder is left out of the installation.
    if(dep STREQUAL "pugixml" AND NOT PUGIXML_INSTALL)
      get_property(added DIRECTORY PROPERTY SUBDIRECTORIES)
      foreach(folder IN LISTS added)
        if(NOT folder IN_LIST before)
          set_property(DIRECTORY ${folder} PROPERTY EXCLUDE_FROM_ALL ON)
        endif()
      endforeach()
    endif()
  endfunction()

  # One that a parent project has is the parent's, which decides its version, options and names,
  # and hydroid-res only links it (#442): one it made before, with FetchContent or without, one it
  # found with find_package, and one it only declared, as its FetchContent_Declare counts then, not
  # that above, and it is made here.
  foreach(dep IN ITEMS pugixml expat)
    set(hydroid_res_fetched_${dep} OFF)
    FetchContent_GetProperties(${dep})
    if(NOT ${dep}_POPULATED AND NOT TARGET ${dep}::${dep})
      hydroid_res_make_available(${dep})
      FetchContent_GetProperties(${dep}) # Its folders, for the add_subdirectory below.
      if(NOT TARGET ${dep}::${dep})
        set(hydroid_res_fetched_${dep} ON)
      endif()
    endif()
  endforeach()
endif()

# The dependencies' options are set as plain variables rather than FORCEd cache entries, so a
# parent project's cache is left alone. Plain variables only override option() under CMP0077,
# which pugixml's cmake_minimum_required(VERSION 3.5) leaves unset.
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)

# A static hydroid-res has the symbols of the pugixml and expat fetched for it, where those of the
# program's own of another version, or built with other options, would clash with them or be used in
# their place (#434). So these two are compiled with other names, which start with hydroid_res_. The
# definitions are PUBLIC, for what else links these targets to call the same names: the tests, and
# a parent project. Installed ones, and those of a parent project, keep their names.
# Install.IsAllAConsumerNeeds fails on a name left out.

if(hydroid_res_fetched_pugixml)
  set(PUGIXML_NO_EXCEPTIONS OFF)
  set(PUGIXML_BUILD_TESTS OFF)
  # Static whatever BUILD_SHARED_LIBS says, so a shared hydroid-res holds it and needs no
  # pugixml DLL next to it (#12). pugixml's option(BUILD_SHARED_LIBS) takes this plain variable
  # under CMP0077. Restoring with an unquoted value unsets it again if it was never set; if it
  # was only a cache entry, the plain variable left behind has the same value.
  set(hydroid_build_shared_libs ${BUILD_SHARED_LIBS})
  set(BUILD_SHARED_LIBS OFF)
  # pugixml has no option to install nothing, but EXCLUDE_FROM_ALL leaves out its install rules
  # (#45), which FetchContent_Declare takes only since CMake 3.28.
  add_subdirectory(${pugixml_SOURCE_DIR} ${pugixml_BINARY_DIR} EXCLUDE_FROM_ALL)
  set(BUILD_SHARED_LIBS ${hydroid_build_shared_libs})
  # Nor does a shared hydroid-res export the pugixml it holds, on Linux and macOS.
  set_target_properties(pugixml-static PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
  # Its namespace, which all that it defines is in.
  target_compile_definitions(pugixml-static PUBLIC pugi=hydroid_res_pugi)
endif()

if(hydroid_res_fetched_expat)
  # Static whatever BUILD_SHARED_LIBS says, as pugixml (#12): expat has an option of its own for
  # that, and builds a static library with hidden visibility, so a shared hydroid-res does not
  # export it either.
  set(EXPAT_SHARED_LIBS OFF)
  set(EXPAT_BUILD_TOOLS OFF)
  set(EXPAT_BUILD_EXAMPLES OFF)
  set(EXPAT_BUILD_TESTS OFF)
  set(EXPAT_BUILD_DOCS OFF)
  set(EXPAT_BUILD_PKGCONFIG OFF)
  set(EXPAT_ENABLE_INSTALL OFF)
  add_subdirectory(${expat_SOURCE_DIR} ${expat_BINARY_DIR})
  # Which a shared library needs to link it in, hydroid-res or one that a static hydroid-res is
  # linked into, and expat, unlike pugixml, does not set.
  set_target_properties(expat PROPERTIES POSITION_INDEPENDENT_CODE ON)
  # The functions of expat.h, each declared at the start of a line or after an XMLPARSEAPI(type),
  # and the type XML_Parser points to, which C++ puts into the names of templates.
  file(STRINGS ${expat_SOURCE_DIR}/lib/expat.h declarations
    REGEX "^(XMLPARSEAPI\\([^)]*\\) )?XML_[A-Z][a-z][A-Za-z_]*\\(")
  if(NOT declarations)
    message(FATAL_ERROR "No function to rename is found in ${expat_SOURCE_DIR}/lib/expat.h")
  endif()
  target_compile_definitions(expat PUBLIC XML_ParserStruct=hydroid_res_XML_ParserStruct)
  foreach(declaration IN LISTS declarations)
    string(REGEX MATCH "(XML_[A-Z][a-z][A-Za-z_]*)\\(" name "${declaration}")
    set(name ${CMAKE_MATCH_1})
    target_compile_definitions(expat PUBLIC ${name}=hydroid_res_${name})
  endforeach()
  # And what its own files share, of internal.h, xmlrole.h and xmltok.h.
  foreach(name IN ITEMS
      _INTERNAL_trim_to_complete_utf8_characters
      g_reparseDeferralEnabledDefault
      testingAccountingGetCountBytesDirect
      testingAccountingGetCountBytesIndirect
      unsignedCharToPrintable
      XmlGetUtf16InternalEncoding
      XmlGetUtf16InternalEncodingNS
      XmlGetUtf8InternalEncoding
      XmlGetUtf8InternalEncodingNS
      XmlInitEncoding
      XmlInitEncodingNS
      XmlInitUnknownEncoding
      XmlInitUnknownEncodingNS
      XmlParseXmlDecl
      XmlParseXmlDeclNS
      XmlPrologStateInit
      XmlPrologStateInitExternalEntity
      XmlSizeOfUnknownEncoding
      XmlUtf16Encode
      XmlUtf8Encode)
    target_compile_definitions(expat PRIVATE ${name}=hydroid_res_${name})
  endforeach()
endif()

if(HYDROID_RES_BUILD_TESTS)
  if(HYDROID_RES_USE_SYSTEM_DEPS)
    find_package(GTest 1.15.2 EXACT REQUIRED CONFIG)
    find_package(nlohmann_json 3.11.3 EXACT REQUIRED CONFIG)
  else()
    # Keep gtest on the same CRT as the rest of the build on MSVC.
    set(gtest_force_shared_crt ON)
    set(INSTALL_GTEST OFF)
    set(BUILD_GMOCK OFF)
    FetchContent_Declare(googletest
      GIT_REPOSITORY https://github.com/google/googletest.git
      GIT_TAG        v1.15.2
      GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(googletest)

    # nlohmann/json: the golden tests read golden/data/*.json with it.
    FetchContent_Declare(nlohmann_json
      URL      https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
      URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(nlohmann_json)

    # The pugixml and expat of a program that has its own, for Install.IsAllAConsumerNeeds: other
    # versions than hydroid-res has. Only fetched, as tests/consumer compiles their sources.
    FetchContent_Declare(other_pugixml
      URL      https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz
      URL_HASH SHA256=655ade57fa703fb421c2eb9a0113b5064bddb145d415dd1f88c79353d90d511a
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SOURCE_SUBDIR hydroid-res-only-fetches-it)
    FetchContent_Declare(other_expat
      URL      https://github.com/libexpat/libexpat/releases/download/R_2_6_4/expat-2.6.4.tar.xz
      URL_HASH SHA256=a695629dae047055b37d50a0ff4776d1d45d0a4c842cf4ccee158441f55ff7ee
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SOURCE_SUBDIR hydroid-res-only-fetches-it)
    FetchContent_MakeAvailable(other_pugixml other_expat)

    # The res/ folders of AppCompat, Material Components and what they use, which are not in this
    # repository, for the tests that merge them into an app. hydroid_res_android_libraries has them
    # in the order of the list. Not with FetchContent, which would run CMake again for each: the
    # name of the folder is as of one of its own, for what keeps those between builds.
    set(hydroid_res_android_libraries "")
    set(folder ${FETCHCONTENT_BASE_DIR}/android_libraries-src)
    file(STRINGS ${PROJECT_SOURCE_DIR}/golden/libraries/libraries.txt libraries REGEX "^[^#]")
    foreach(library IN LISTS libraries)
      string(REPLACE " " ";" library "${library}")
      list(GET library 1 sha256)
      list(GET library 2 url)
      get_filename_component(aar ${url} NAME)
      get_filename_component(name ${url} NAME_WLE)
      # Named by the hash too, so that another version never leaves its files in this one's.
      string(SUBSTRING ${sha256} 0 8 hash)
      set(name ${name}-${hash})
      if(NOT EXISTS ${folder}/${name}/res)
        # Tried three times, as a server may fail for a moment. Without EXPECTED_HASH, with which a
        # download that fails is an error at once, also with STATUS.
        set(waits 5 20)
        while(TRUE)
          file(DOWNLOAD ${url} ${folder}/${aar} TLS_VERIFY ON INACTIVITY_TIMEOUT 60 STATUS status)
          list(GET status 0 code)
          if(code EQUAL 0)
            break()
          elseif(NOT waits)
            message(FATAL_ERROR "${url}: ${status}")
          endif()
          list(POP_FRONT waits wait)
          message(STATUS "${url}: ${status}, again in ${wait} seconds")
          execute_process(COMMAND ${CMAKE_COMMAND} -E sleep ${wait})
        endwhile()
        file(SHA256 ${folder}/${aar} actual)
        if(NOT actual STREQUAL sha256)
          message(FATAL_ERROR "${url}: its SHA-256 is ${actual}, not ${sha256}")
        endif()
        file(REMOVE_RECURSE ${folder}/unpacked)
        file(ARCHIVE_EXTRACT INPUT ${folder}/${aar} DESTINATION ${folder}/unpacked PATTERNS "res/*")
        file(RENAME ${folder}/unpacked ${folder}/${name})
        file(REMOVE ${folder}/${aar})
      endif()
      list(APPEND hydroid_res_android_libraries ${folder}/${name}/res)
    endforeach()
  endif()
endif()
