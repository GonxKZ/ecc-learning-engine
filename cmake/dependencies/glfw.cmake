# GLFW 3.5.1, for the window and its OpenGL context. Its license is in
# third_party/licenses/glfw.md.
#
# Its joysticks cannot be used yet: openJoystickDevice() writes past the end of
# `guid` if a device has a name that is not ASCII and does not say its vendor.
include(FetchContent)
FetchContent_Declare(glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG d9d6f0f1f967807ffade6598ea9a631ebaf37a56 # v3.5.1
  SYSTEM)

block()
  set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)
  set(GLFW_LIBRARY_TYPE STATIC)
  set(GLFW_BUILD_DOCS OFF)
  set(GLFW_INSTALL OFF)
  # By name. GLFW would look for these two and write where they are in this
  # computer into the installed package.
  set(RT_LIBRARY rt)
  set(MATH_LIBRARY m)
  FetchContent_MakeAvailable(glfw)
endblock()
