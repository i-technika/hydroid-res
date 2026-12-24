# Installs hydroid-res from parent/, a project that adds its source, and fails unless that keeps the
# licenses of both (#439), and unless the package of a shared hydroid-res made with
# HYDROID_RES_USE_SYSTEM_DEPS is found where there is no pugixml or expat (#440). SOURCE is
# hydroid-res, DIR a folder of this test's own; Nested.cmake says the rest.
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

# Fails unless find_package(hydroid-res) says as `found` of what is in DIR/<name>.
function(find name found)
  run("Looking for the hydroid-res of ${name}"
    ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_LIST_DIR}/finder -B ${DIR}/finder ${generator}
      -Dhydroid-res_ROOT=${DIR}/${name} -DREQUESTS=${found} ${ARGN})
  file(REMOVE_RECURSE ${DIR}/finder)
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

set(packages ${CMAKE_CURRENT_LIST_DIR}/parent/packages)
set(installed -DHYDROID_RES_USE_SYSTEM_DEPS=ON -DCMAKE_PREFIX_PATH=${packages})
install_parent(shared -DBUILD_SHARED_LIBS=ON ${installed})
install_parent(static -DBUILD_SHARED_LIBS=OFF ${installed})
# The expat of packages/ is shared and its pugixml static, so a shared hydroid-res has use of the
# first alone, for the linker to know where it is.
find(shared 1 -DWITHOUT=expat::expat)
find(shared 1 -DCMAKE_PREFIX_PATH=${packages} -DWITH=expat::expat -DWITHOUT=pugixml::pugixml)
find(static 0)
find(static 1 -DCMAKE_PREFIX_PATH=${packages} "-DWITH=expat::expat|pugixml::pugixml")
file(REMOVE_RECURSE ${DIR})
