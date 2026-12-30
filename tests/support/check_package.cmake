# Installs the project, moves the folder to another place and uses it from
# there: runs a program, and compiles tests/package against the library.
#
#   cmake -D SOURCE_DIR=<repository> -D BUILD_DIR=<build folder> -D CONFIG=<configuration>
#         -D WORK_DIR=<scratch folder> -D GENERATOR=<generator> -D CXX=<compiler>
#         -P check_package.cmake
cmake_minimum_required(VERSION 3.25)

foreach(variable IN ITEMS SOURCE_DIR BUILD_DIR CONFIG WORK_DIR GENERATOR CXX)
  if(NOT DEFINED ${variable})
    message(FATAL_ERROR "check_package.cmake needs -D ${variable}=...")
  endif()
endforeach()

# Runs a command, stops if it fails and leaves what it wrote in "output".
function(run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE code OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT code EQUAL 0)
    list(JOIN ARGN " " command)
    message(FATAL_ERROR "${command}\nended with ${code}:\n${output}")
  endif()
  set(output "${output}" PARENT_SCOPE)
endfunction()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
run("${CMAKE_COMMAND}" --install "${BUILD_DIR}" --config "${CONFIG}" --prefix "${WORK_DIR}/installed")
set(package "${WORK_DIR}/moved")
file(RENAME "${WORK_DIR}/installed" "${package}")

# The licenses go with the binaries.
file(GLOB licenses RELATIVE "${SOURCE_DIR}" "${SOURCE_DIR}/third_party/licenses/*.md")
foreach(file IN ITEMS LICENSE THIRD_PARTY_NOTICES.md ${licenses})
  run("${CMAKE_COMMAND}" -E compare_files "${SOURCE_DIR}/${file}" "${package}/share/doc/ECScope/${file}")
endforeach()

# Nothing points to the folders of this computer.
file(GLOB_RECURSE cmake_files "${package}/*.cmake")
foreach(file IN LISTS cmake_files)
  file(READ "${file}" content)
  foreach(folder IN ITEMS "${SOURCE_DIR}" "${BUILD_DIR}" "${WORK_DIR}")
    string(FIND "${content}" "${folder}" position)
    if(NOT position EQUAL -1)
      message(SEND_ERROR "${file} contains the path ${folder}")
    endif()
  endforeach()
endforeach()

run("${package}/bin/ecscope_minimal")

run("${CMAKE_COMMAND}" -S "${SOURCE_DIR}/tests/package" -B "${WORK_DIR}/build" -G "${GENERATOR}"
  "-DCMAKE_CXX_COMPILER=${CXX}" "-DCMAKE_BUILD_TYPE=${CONFIG}" "-DCMAKE_PREFIX_PATH=${package}"
  "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=${WORK_DIR}/bin/$<0:>")
run("${CMAKE_COMMAND}" --build "${WORK_DIR}/build" --config "${CONFIG}")
run("${WORK_DIR}/bin/uses_ecscope")
if(NOT output STREQUAL "EntityID(0:1) is at 3, 4\n")
  message(SEND_ERROR "uses_ecscope wrote:\n${output}")
endif()

# A program that opens a window needs more than the library of the module. It is
# compiled if the module is in the package, and run without a screen.
if(EXISTS "${package}/include/ecscope/graphics")
  run("${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_LIST_DIR}/graphics_package" -B "${WORK_DIR}/graphics" -G "${GENERATOR}"
    "-DPROGRAM=${SOURCE_DIR}/tests/graphics/crossing_ball.cpp"
    "-DCMAKE_CXX_COMPILER=${CXX}" "-DCMAKE_BUILD_TYPE=${CONFIG}" "-DCMAKE_PREFIX_PATH=${package}"
    "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=${WORK_DIR}/bin/$<0:>")
  run("${CMAKE_COMMAND}" --build "${WORK_DIR}/graphics" --config "${CONFIG}")
  execute_process(
    COMMAND "${CMAKE_CURRENT_LIST_DIR}/with_display.sh" none "${WORK_DIR}/bin/uses_ecscope_graphics"
    RESULT_VARIABLE code ERROR_VARIABLE output)
  if(NOT code EQUAL 1 OR NOT output MATCHES "^There is no screen to open a window on")
    message(SEND_ERROR "uses_ecscope_graphics ended with ${code} and wrote:\n${output}")
  endif()
endif()

# A version or a module that the package does not have is not found.
file(WRITE "${WORK_DIR}/other/CMakeLists.txt" [[
cmake_minimum_required(VERSION 3.25)
project(Other LANGUAGES CXX)
find_package(ECScope CONFIG QUIET COMPONENTS core memory ecs)
if(NOT ECScope_FOUND)
  message(SEND_ERROR "The package should have been found")
endif()
find_package(ECScope CONFIG QUIET COMPONENTS core antigravity)
if(ECScope_FOUND)
  message(SEND_ERROR "The package has no module called antigravity")
endif()
find_package(ECScope 0.0 CONFIG QUIET)
if(ECScope_FOUND)
  message(SEND_ERROR "Before 1.0, a program made for a minor version cannot use the next one")
endif()
]])
run("${CMAKE_COMMAND}" -S "${WORK_DIR}/other" -B "${WORK_DIR}/other/build" -G "${GENERATOR}"
  "-DCMAKE_CXX_COMPILER=${CXX}" "-DCMAKE_PREFIX_PATH=${package}")
