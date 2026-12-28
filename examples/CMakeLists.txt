# The examples are grouped by level. A level joins the build when it has a
# CMakeLists.txt with one ecscope_add_example() for each program.
foreach(level IN ITEMS beginner intermediate advanced)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${level}/CMakeLists.txt")
    add_subdirectory(${level})
  endif()
endforeach()
