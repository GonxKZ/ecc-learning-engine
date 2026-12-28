# Checks that each dependency has its file in third_party/licenses, and that
# the file is about the version that CMake downloads.
#
#   cmake -D SOURCE_DIR=<repository> -P check_licenses.cmake
cmake_minimum_required(VERSION 3.25)

file(GLOB dependencies "${SOURCE_DIR}/cmake/dependencies/*.cmake")
foreach(file IN LISTS dependencies)
  file(READ "${file}" content)
  if(NOT content MATCHES "FetchContent_Declare")
    continue()  # It is not downloaded: it has to be in the system.
  endif()
  cmake_path(GET file STEM name)
  if(NOT content MATCHES "GIT_TAG ([0-9a-f]+) # v([0-9.]+)")
    message(SEND_ERROR "${file} has to give the full commit, with the version in a comment")
    continue()
  endif()
  set(commit "${CMAKE_MATCH_1}")
  set(version "${CMAKE_MATCH_2}")
  set(license "${SOURCE_DIR}/third_party/licenses/${name}.md")
  if(NOT EXISTS "${license}")
    message(SEND_ERROR "${name} has no ${license}")
    continue()
  endif()
  file(READ "${license}" text)
  foreach(expected IN ITEMS "Commit: `${commit}`" "Version: ${version}\n")
    string(FIND "${text}" "${expected}" position)
    if(position EQUAL -1)
      message(SEND_ERROR "${license} should say: ${expected}")
    endif()
  endforeach()
endforeach()

# The security workflow looks up these commits in a list of advisories.
file(GLOB licenses "${SOURCE_DIR}/third_party/licenses/*.md")
foreach(file IN LISTS licenses)
  file(STRINGS "${file}" commits REGEX "^- Commit: `[0-9a-f]+`$")
  list(LENGTH commits count)
  if(NOT count EQUAL 1)
    message(SEND_ERROR "${file} has to give one commit and gives ${count}")
  endif()
endforeach()
