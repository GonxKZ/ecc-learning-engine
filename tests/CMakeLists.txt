# Each folder with a CMakeLists.txt has the tests of one module. The exception
# is package/, which is a project of its own: it uses the installed library.
file(GLOB files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*/CMakeLists.txt")
list(FILTER files EXCLUDE REGEX "/package/CMakeLists.txt$")
foreach(file IN LISTS files)
  cmake_path(GET file PARENT_PATH folder)
  add_subdirectory("${folder}")
endforeach()
