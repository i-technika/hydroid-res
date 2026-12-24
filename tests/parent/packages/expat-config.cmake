# An installed expat, a shared one. There is no such file: nothing links it.
foreach(name IN ITEMS expat twin)
  add_library(expat::${name} SHARED IMPORTED)
  set_target_properties(expat::${name} PROPERTIES
    IMPORTED_LOCATION ${CMAKE_CURRENT_LIST_DIR}/expat.none
    IMPORTED_IMPLIB ${CMAKE_CURRENT_LIST_DIR}/expat.none)
endforeach()
