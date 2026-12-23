# Fails unless hydroid-res's VERSION is PROJECT_VERSION and its SOVERSION is the ABI version
# src/CMakeLists.txt promises: major.minor, as a minor release may break the ABI of the C++ API
# (#13, #102). All three from tests/CMakeLists.txt.

if(NOT VERSION STREQUAL PROJECT_VERSION)
  message(FATAL_ERROR "hydroid-res VERSION is '${VERSION}', not '${PROJECT_VERSION}'")
endif()

string(REGEX MATCH "^[0-9]+\\.[0-9]+" expected "${PROJECT_VERSION}")
if(NOT SOVERSION STREQUAL expected)
  message(FATAL_ERROR
    "hydroid-res SOVERSION is '${SOVERSION}', not '${expected}' for ${PROJECT_VERSION}")
endif()
message(STATUS "hydroid-res: VERSION ${VERSION}, SOVERSION ${SOVERSION}")
