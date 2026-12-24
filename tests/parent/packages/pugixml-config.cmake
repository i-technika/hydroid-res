# An installed pugixml, static or, with BUILD_SHARED_LIBS and PUGIXML=package, shared. There is no
# such file: nothing links it.
set(type STATIC)
if(BUILD_SHARED_LIBS AND PUGIXML STREQUAL "package")
  set(type SHARED)
endif()
foreach(name IN ITEMS pugixml twin)
  add_library(pugixml::${name} ${type} IMPORTED)
  set_target_properties(pugixml::${name} PROPERTIES
    IMPORTED_LOCATION ${CMAKE_CURRENT_LIST_DIR}/pugixml.none
    IMPORTED_IMPLIB ${CMAKE_CURRENT_LIST_DIR}/pugixml.none)
endforeach()
