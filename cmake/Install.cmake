# What `cmake --install` writes: the library, include/ with the generated VersionNumber.h,
# hydroid-rc, the CMake package that find_package(hydroid-res) reads, and the licenses (#45).
#
# Components, for `cmake --install --component`: hydroid-res, all a project that uses the library
# needs, and hydroid-rc, the tool. They are two CMake exports as well, so that a folder can have
# the library of several configurations, as Windows needs, and one hydroid-rc.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(hydroid_res_package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/hydroid-res)

# What the installed library needs the package of: static, an installed pugixml and expat, and
# nothing where it holds those fetched for it (src/CMakeLists.txt). Shared, it is linked with them
# already (#440). One of a parent project is in no package to look for, and another version than
# THIRD_PARTY_NOTICES.txt says.
get_target_property(hydroid_res_type hydroid-res TYPE)
set(hydroid_res_dependencies "")
if(HYDROID_RES_USE_SYSTEM_DEPS)
  if(hydroid_res_type STREQUAL "STATIC_LIBRARY")
    string(JOIN "\n" hydroid_res_dependencies
      "find_dependency(pugixml ${pugixml_VERSION} EXACT CONFIG)"
      "find_dependency(expat ${expat_VERSION} EXACT CONFIG)")
  endif()
elseif(NOT hydroid_res_fetched_pugixml OR NOT hydroid_res_fetched_expat)
  message(FATAL_ERROR "HYDROID_RES_INSTALL needs the pugixml and expat that hydroid-res fetches, "
    "or HYDROID_RES_USE_SYSTEM_DEPS, but this project made or declared one of them first")
endif()

set_target_properties(hydroid-res PROPERTIES EXPORT_NAME res)
install(TARGETS hydroid-res EXPORT hydroid-res-targets
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT hydroid-res
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT hydroid-res
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT hydroid-res
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
if(MSVC AND hydroid_res_type STREQUAL "SHARED_LIBRARY")
  # What a debugger needs of the DLL, beside it. Not every configuration makes one: Release does not
  # unless it is asked to (#474).
  install(FILES $<TARGET_PDB_FILE:hydroid-res>
    DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT hydroid-res OPTIONAL)
endif()
install(DIRECTORY ${PROJECT_SOURCE_DIR}/include/ ${PROJECT_BINARY_DIR}/include/
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT hydroid-res
  FILES_MATCHING PATTERN "*.h")
install(EXPORT hydroid-res-targets NAMESPACE hydroid::
  DESTINATION ${hydroid_res_package_dir} COMPONENT hydroid-res)

if(TARGET hydroid-rc)
  set_target_properties(hydroid-rc PROPERTIES EXPORT_NAME rc)
  if(hydroid_res_type STREQUAL "SHARED_LIBRARY")
    # Where the shared library is from hydroid-rc, wherever both are moved to. Windows looks in the
    # folder of the .exe, where the DLL is.
    file(RELATIVE_PATH libdir ${CMAKE_INSTALL_FULL_BINDIR} ${CMAKE_INSTALL_FULL_LIBDIR})
    if(APPLE)
      set_target_properties(hydroid-rc PROPERTIES INSTALL_RPATH "@loader_path/${libdir}")
    else()
      set_target_properties(hydroid-rc PROPERTIES INSTALL_RPATH "$ORIGIN/${libdir}")
    endif()
  endif()
  install(TARGETS hydroid-rc EXPORT hydroid-rc-targets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT hydroid-rc)
  install(EXPORT hydroid-rc-targets NAMESPACE hydroid::
    DESTINATION ${hydroid_res_package_dir} COMPONENT hydroid-rc)
endif()

configure_package_config_file(${CMAKE_CURRENT_LIST_DIR}/hydroid-res-config.cmake.in
  ${PROJECT_BINARY_DIR}/hydroid-res-config.cmake
  INSTALL_DESTINATION ${hydroid_res_package_dir}
  NO_SET_AND_CHECK_MACRO
  NO_CHECK_REQUIRED_COMPONENTS_MACRO)
# find_package runs where a program is built again, and what builds with 1.0 builds with any later
# 1.x (README.md, "Compatibility"), so find_package(hydroid-res 1.0) finds those too (#443). The ABI
# is what the SOVERSION is for (src/CMakeLists.txt).
write_basic_package_version_file(${PROJECT_BINARY_DIR}/hydroid-res-config-version.cmake
  COMPATIBILITY SameMajorVersion)
install(FILES
  ${PROJECT_BINARY_DIR}/hydroid-res-config.cmake
  ${PROJECT_BINARY_DIR}/hydroid-res-config-version.cmake
  DESTINATION ${hydroid_res_package_dir} COMPONENT hydroid-res)

# CMAKE_INSTALL_DOCDIR is named after the project that included GNUInstallDirs first. In a parent
# project that may be the parent, whose LICENSE and this one would be the same file (#439).
if(PROJECT_IS_TOP_LEVEL)
  set(hydroid_res_doc_dir ${CMAKE_INSTALL_DOCDIR})
else()
  set(hydroid_res_doc_dir ${CMAKE_INSTALL_DATAROOTDIR}/doc/hydroid-res)
endif()
install(FILES ${PROJECT_SOURCE_DIR}/LICENSE ${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.txt
  DESTINATION ${hydroid_res_doc_dir} COMPONENT hydroid-res)
