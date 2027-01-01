# Fails unless the URLs in PACKAGE, the Package.swift of the repository, are of the release of
# PROJECT_VERSION, and README, its README.md, takes the source of that version in its example for the
# web. All from tests/CMakeLists.txt.

file(READ ${PACKAGE} text)
foreach(name IN ITEMS CHydroidRes.xcframework.zip hydroid-rc.artifactbundle.zip)
  string(FIND "${text}" "/releases/download/v${PROJECT_VERSION}/${name}\"" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${PACKAGE} does not name ${name} of the release v${PROJECT_VERSION}")
  endif()
endforeach()

file(STRINGS ${README} tags REGEX "GIT_TAG v[0-9]")
if(NOT tags)
  message(FATAL_ERROR "${README} has no GIT_TAG of a release")
endif()
foreach(tag IN LISTS tags)
  string(FIND "${tag}" "GIT_TAG v${PROJECT_VERSION})" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${README} does not take v${PROJECT_VERSION}:${tag}")
  endif()
endforeach()
