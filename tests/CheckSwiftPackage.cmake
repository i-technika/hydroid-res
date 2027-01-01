# Fails unless the URLs in PACKAGE, the Package.swift of the repository, are of the release of
# PROJECT_VERSION. Both from tests/CMakeLists.txt.

file(READ ${PACKAGE} text)
foreach(name IN ITEMS CHydroidRes.xcframework.zip hydroid-rc.artifactbundle.zip)
  string(FIND "${text}" "/releases/download/v${PROJECT_VERSION}/${name}\"" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${PACKAGE} does not name ${name} of the release v${PROJECT_VERSION}")
  endif()
endforeach()
