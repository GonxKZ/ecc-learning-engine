# ecscope_add_drawing_test(<name> SOURCES <file>... [MODULES <module>...])
# Like ecscope_add_test(), for the tests that need a screen. In Linux each one
# has its own, see with_display.sh. What they share is in
# "support/drawing_test.hpp".
function(ecscope_add_drawing_test name)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(launcher "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/with_display.sh" x11)
    # The second one is the way to do it before CMake 3.29.
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
      set(CMAKE_TEST_LAUNCHER ${launcher})
    else()
      set(CMAKE_CROSSCOMPILING_EMULATOR ${launcher})
    endif()
  endif()
  ecscope_add_test(${name} ${ARGN})
  if(TARGET ecscope_${name}_tests)
    target_include_directories(ecscope_${name}_tests PRIVATE "${PROJECT_SOURCE_DIR}/tests")
    target_sources(ecscope_${name}_tests PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/sanitizer_options.cpp")
  endif()
endfunction()
