# GoogleTest 1.18.0, for the tests. Its license is in
# third_party/licenses/googletest.md.
include(FetchContent)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG 063de7e9578f82b369302001269680b4b1553359 # v1.18.0
  SYSTEM)

block()
  set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)
  set(BUILD_GMOCK OFF)
  set(INSTALL_GTEST OFF)
  set(gtest_force_shared_crt ON)
  FetchContent_MakeAvailable(googletest)
endblock()
