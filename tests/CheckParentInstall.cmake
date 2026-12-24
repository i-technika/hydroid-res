# Installs hydroid-res from parent/, a project that adds its source, and fails unless that keeps the
# licenses of both (#439). SOURCE is hydroid-res, DIR a folder of this test's own; Nested.cmake says
# the rest.
include(${CMAKE_CURRENT_LIST_DIR}/Nested.cmake)

# Configures parent/ into DIR/<name>-build and installs it into DIR/<name>. Nothing is built, so the
# library is an empty file.
function(install_parent name)
  run("Configuring the parent, ${name}"
    ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_LIST_DIR}/parent -B ${DIR}/${name}-build ${generator}
      -C ${CACHE} -DHYDROID_RES_SOURCE=${SOURCE} -DPUGIXML=none -DEXPAT=none
      -DHYDROID_RES_INSTALL=ON -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_SKIP_RPATH=ON
      -DCMAKE_BUILD_TYPE=Release ${ARGN})
  file(STRINGS ${DIR}/${name}-build/files-Release.txt files)
  foreach(file IN LISTS files)
    file(WRITE ${file} "") # In a folder that a multi-config generator has not made yet.
  endforeach()
  run("Installing the parent, ${name}"
    ${CMAKE_COMMAND} --install ${DIR}/${name}-build --config Release --prefix ${DIR}/${name})
endfunction()

file(REMOVE_RECURSE ${DIR})

install_parent(licenses -DBUILD_SHARED_LIBS=OFF)
set(doc ${DIR}/licenses/share/doc)
file(READ ${doc}/hydroid-res-parent/LICENSE license)
if(NOT license STREQUAL "The parent's\n")
  message(FATAL_ERROR "The LICENSE of the parent is now:\n${license}")
endif()
foreach(file IN ITEMS LICENSE THIRD_PARTY_NOTICES.txt)
  file(READ ${SOURCE}/${file} expected)
  file(READ ${doc}/hydroid-res/${file} text)
  if(NOT text STREQUAL expected)
    message(FATAL_ERROR "The ${file} of hydroid-res is now:\n${text}")
  endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
