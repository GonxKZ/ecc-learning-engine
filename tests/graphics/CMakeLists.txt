include("${PROJECT_SOURCE_DIR}/tests/support/DrawingTests.cmake")

# The headers are listed to check their format. What does not draw does not need
# a screen.
ecscope_add_test(graphics_data
  SOURCES
    camera_test.cpp
    image_test.cpp
    png_writer.hpp
  MODULES graphics)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(only_linux window_on_x11_test.cpp)
endif()
ecscope_add_drawing_test(graphics
  SOURCES
    device_test.cpp
    entities_test.cpp
    guide_test.cpp
    opengl_objects.hpp
    renderer2d_fixture.hpp
    renderer2d_test.cpp
    window_test.cpp
    ${only_linux}
  MODULES graphics)
if(NOT TARGET ecscope_graphics_tests)
  return()
endif()
# Some tests ask OpenGL and GLFW what the library has really done.
target_link_libraries(ecscope_graphics_tests PRIVATE glad glfw)
target_compile_definitions(ecscope_graphics_tests PRIVATE
  ECSCOPE_IMAGES_DIR="${PROJECT_SOURCE_DIR}/docs/images/graphics")

# A program that opens a window, draws on it and says what it has used, and the
# first one of the guide.
foreach(program IN ITEMS window_probe crossing_ball)
  ecscope_add_program(ecscope_${program} built
    SOURCES ${program}.cpp "${PROJECT_SOURCE_DIR}/tests/support/sanitizer_options.cpp"
    MODULES graphics)
endforeach()
target_link_libraries(ecscope_window_probe PRIVATE glfw)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  return()
endif()

# GLFW already needs the headers of Xlib.
find_package(X11 REQUIRED)
target_link_libraries(ecscope_graphics_tests PRIVATE X11::X11)

# add_screen_test(<name> <screen> <expression> <program> [<argument>...])
# Runs a program on X11, on Wayland or without a screen (see with_display.sh),
# and compares what it writes with a regular expression.
function(add_screen_test name screen expression program)
  add_test(NAME graphics.${name}
    COMMAND "${PROJECT_SOURCE_DIR}/tests/support/with_display.sh" ${screen} $<TARGET_FILE:${program}> ${ARGN})
  set_tests_properties(graphics.${name} PROPERTIES
    TIMEOUT 120
    PASS_REGULAR_EXPRESSION "${expression}"
    SKIP_REGULAR_EXPRESSION "is not installed, so there is no screen")
endfunction()

set(red_on_black "Center: 255, 0, 0\nCorner: 0, 0, 0\n")
add_screen_test(window_on_x11 x11
  "Window: X11, 1280 by 720\n.*${red_on_black}" ecscope_window_probe)
add_screen_test(window_on_wayland wayland
  "Window: Wayland, 1280 by 720\n.*${red_on_black}" ecscope_window_probe)
add_screen_test(no_screen_is_an_error none
  "There is no screen to open a window on.*The program goes on" ecscope_window_probe)
add_screen_test(an_older_opengl_is_an_error x11
  "The driver has not given a window with OpenGL 4.5.*The program goes on" ecscope_window_probe)
set_tests_properties(graphics.an_older_opengl_is_an_error PROPERTIES ENVIRONMENT "MESA_GL_VERSION_OVERRIDE=4.4")

add_test(NAME graphics.the_ball_crosses_the_window
  COMMAND "${PROJECT_SOURCE_DIR}/tests/support/with_display.sh" x11 $<TARGET_FILE:ecscope_crossing_ball>)
# The tests above run on X11, one by one. These are all of them, on Wayland.
add_test(NAME graphics.all_the_tests_on_wayland
  COMMAND "${PROJECT_SOURCE_DIR}/tests/support/with_display.sh" wayland $<TARGET_FILE:ecscope_graphics_tests> --gtest_brief=1)
set_tests_properties(graphics.the_ball_crosses_the_window graphics.all_the_tests_on_wayland PROPERTIES
  TIMEOUT 300
  SKIP_REGULAR_EXPRESSION "is not installed, so there is no screen")

# Without a screen, a test that draws is skipped, or fails where there has to be
# one. Both say why.
set(any_test ecscope_graphics_tests --gtest_filter=WindowTest.ItSaysWhenItsCloseButtonIsPressed)
add_screen_test(no_screen_skips_a_test none "There is no screen.*\\[  SKIPPED \\] 1 test" ${any_test})
set_tests_properties(graphics.no_screen_skips_a_test PROPERTIES ENVIRONMENT "ECSCOPE_REQUIRE_DISPLAY=0")
add_screen_test(no_screen_fails_a_test none "There is no screen.*\\[  FAILED  \\] 1 test" ${any_test})
set_tests_properties(graphics.no_screen_fails_a_test PROPERTIES ENVIRONMENT "ECSCOPE_REQUIRE_DISPLAY=1")
