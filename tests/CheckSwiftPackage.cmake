# Fails unless the URL in PACKAGE, the Package.swift of the repository, is of the release of
# PROJECT_VERSION. Both from tests/CMakeLists.txt.

file(READ ${PACKAGE} text)
string(FIND "${text}" "/releases/download/v${PROJECT_VERSION}/CHydroidRes.xcframework.zip\"" at)
if(at EQUAL -1)
  message(FATAL_ERROR "${PACKAGE} does not name the release v${PROJECT_VERSION}")
endif()
