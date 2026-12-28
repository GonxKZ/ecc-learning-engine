include("${PROJECT_SOURCE_DIR}/tests/support/DrawingTests.cmake")

ecscope_add_drawing_test(graphics
  SOURCES
    device_test.cpp
  MODULES graphics)
if(NOT TARGET ecscope_graphics_tests)
  return()
endif()
# Some tests ask OpenGL what the library has really done.
target_link_libraries(ecscope_graphics_tests PRIVATE glad)
