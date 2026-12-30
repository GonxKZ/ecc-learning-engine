# Configures the project with different options and checks what each one adds to
# the build or takes away from it. Nothing is compiled.
#
# It works on a copy of the project with one more module, "extra", so it also
# checks that a new folder joins the build without touching anything else.
#
#   cmake -D SOURCE_DIR=<repository> -D WORK_DIR=<scratch folder>
#         -D GENERATOR=<generator> -D CXX=<compiler>
#         -D GOOGLETEST_DIR=<sources of GoogleTest> -P check_options.cmake
cmake_minimum_required(VERSION 3.25)

foreach(variable IN ITEMS SOURCE_DIR WORK_DIR GENERATOR CXX GOOGLETEST_DIR)
  if(NOT DEFINED ${variable})
    message(FATAL_ERROR "check_options.cmake needs -D ${variable}=...")
  endif()
endforeach()

set(copy "${WORK_DIR}/source")
set(build "${WORK_DIR}/build")
file(REMOVE_RECURSE "${WORK_DIR}")
foreach(path IN ITEMS
    CMakeLists.txt cmake include src/core src/memory src/ecs src/graphics src/app LICENSE THIRD_PARTY_NOTICES.md
    third_party/glad third_party/licenses tests/CMakeLists.txt benchmarks/CMakeLists.txt examples/CMakeLists.txt)
  if(EXISTS "${SOURCE_DIR}/${path}")
    cmake_path(GET path PARENT_PATH parent)
    file(COPY "${SOURCE_DIR}/${path}" DESTINATION "${copy}/${parent}")
  endif()
endforeach()
file(COPY "${CMAKE_CURRENT_LIST_DIR}/new_module/" DESTINATION "${copy}")

# Runs CMake with the given arguments and forgets the options of the previous
# run. Leaves the exit code in "code" and everything it printed in "output".
function(configure)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${copy}" -B "${build}" -G "${GENERATOR}" -U "ECSCOPE_*"
            "-DCMAKE_CXX_COMPILER=${CXX}" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
            "-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=${GOOGLETEST_DIR}"
            ${ARGN}
    RESULT_VARIABLE code
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
  set(code "${code}" PARENT_SCOPE)
  set(output "${output}" PARENT_SCOPE)
  list(JOIN ARGN " " arguments)
  set(arguments "${arguments}" PARENT_SCOPE)
endfunction()

# expect_targets([HAS <target>...] [LACKS <target>...])
function(expect_targets)
  cmake_parse_arguments(PARSE_ARGV 0 arg "" "" "HAS;LACKS")
  if(NOT code EQUAL 0)
    message(SEND_ERROR "[${arguments}] CMake stopped with ${code}:\n${output}")
    return()
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --target help OUTPUT_VARIABLE targets)
  foreach(target IN LISTS arg_HAS)
    if(NOT targets MATCHES "(^|[ \n])${target}(:|\n|$)")
      message(SEND_ERROR "[${arguments}] ${target} should be in the build and is not")
    endif()
  endforeach()
  foreach(target IN LISTS arg_LACKS)
    if(targets MATCHES "(^|[ \n])${target}(:|\n|$)")
      message(SEND_ERROR "[${arguments}] ${target} should not be in the build and is")
    endif()
  endforeach()
endfunction()

# expect_error(<text>...): CMake has to stop, and its message has to contain
# every text.
function(expect_error)
  if(code EQUAL 0)
    message(SEND_ERROR "[${arguments}] CMake should have stopped and did not")
  endif()
  expect_output(${ARGN})
endfunction()

# CMake breaks long messages into lines, so blanks are not compared.
function(expect_output)
  string(REGEX REPLACE "[ \n]+" " " flat "${output}")
  foreach(text IN LISTS ARGN)
    string(FIND "${flat}" "${text}" position)
    if(position EQUAL -1)
      message(SEND_ERROR "[${arguments}] the output does not contain \"${text}\":\n${output}")
    endif()
  endforeach()
endfunction()

function(expect_no_warnings)
  if(output MATCHES "CMake [A-Za-z ]*Warning")
    message(SEND_ERROR "[${arguments}] there should be no warnings:\n${output}")
  endif()
endfunction()

# By default: the three modules, the programs and the tests. The new module and
# graphics are off by default, and the measurements and examples have to be asked
# for.
configure()
expect_targets(
  HAS ecscope_core ecscope_memory ecscope_ecs ecscope_console ecscope_minimal ecscope_core_checks_tests
  LACKS ecscope_graphics glfw ecscope_extra ecscope_extra_tests ecscope_extra_benchmarks ecscope_example_hello)
expect_no_warnings()

# Without graphics, nothing looks for the libraries that it needs. What CMake
# looks for or downloads is in the names of its cache.
file(STRINGS "${build}/CMakeCache.txt" names REGEX "^[A-Za-z]")
list(TRANSFORM names REPLACE "[:=].*" "")
list(TRANSFORM names TOUPPER)
list(FILTER names INCLUDE REGEX "GLFW|OPENGL|X11|WAYLAND|_STB$")
if(names)
  message(SEND_ERROR "[${arguments}] CMake has looked for libraries of graphics: ${names}")
endif()

# The libraries are not needed to look at the targets.
set(graphics_libraries
  "-DFETCHCONTENT_SOURCE_DIR_GLFW=${CMAKE_CURRENT_LIST_DIR}/stub_graphics/glfw"
  "-DFETCHCONTENT_SOURCE_DIR_STB=${CMAKE_CURRENT_LIST_DIR}/stub_graphics")
configure(-DECSCOPE_ENABLE_GRAPHICS=ON ${graphics_libraries})
expect_targets(HAS ecscope_graphics)

# One option per module, and one for all of them.
configure(-DECSCOPE_ENABLE_EXTRA=ON)
expect_targets(HAS ecscope_extra ecscope_extra_tests)
configure(-DECSCOPE_ENABLE_ALL=ON ${graphics_libraries})
expect_targets(HAS ecscope_extra ecscope_extra_tests)
configure(-DECSCOPE_ENABLE_ALL=ON -DECSCOPE_ENABLE_ECS=OFF ${graphics_libraries})
expect_targets(HAS ecscope_ecs ecscope_console)

# Without a module, what needs it is left out.
configure(-DECSCOPE_ENABLE_ECS=OFF)
expect_targets(HAS ecscope_core ecscope_memory LACKS ecscope_ecs ecscope_console ecscope_minimal)
expect_output("ecscope_console is not built")
configure(-DECSCOPE_ENABLE_ECS=OFF -DECSCOPE_ENABLE_MEMORY=OFF)
expect_targets(HAS ecscope_core LACKS ecscope_memory ecscope_ecs)

# A module that is on cannot do without the ones it needs.
configure(-DECSCOPE_ENABLE_MEMORY=OFF)
expect_error("ecs needs memory" "ECSCOPE_ENABLE_MEMORY=ON" "ECSCOPE_ENABLE_ECS=OFF")

# What is built around the modules.
configure(-DECSCOPE_BUILD_TESTS=OFF)
expect_targets(HAS ecscope_core LACKS ecscope_core_checks_tests)
configure(-DECSCOPE_BUILD_BENCHMARKS=ON -DECSCOPE_ENABLE_EXTRA=ON
  "-DFETCHCONTENT_SOURCE_DIR_BENCHMARK=${CMAKE_CURRENT_LIST_DIR}/stub_benchmark")
expect_targets(HAS ecscope_extra_benchmarks)
configure(-DECSCOPE_BUILD_EXAMPLES=ON)
expect_targets(HAS ecscope_example_hello)

# Sanitizers reach the compiler. A wrong name stops CMake, and so do two that
# cannot work together.
configure(-DECSCOPE_SANITIZERS=address,undefined)
expect_targets(HAS ecscope_core)
file(READ "${build}/compile_commands.json" commands)
if(NOT commands MATCHES "-fsanitize=address,undefined")
  message(SEND_ERROR "[${arguments}] the compiler does not receive -fsanitize=address,undefined")
endif()
configure(-DECSCOPE_SANITIZERS=adress)
expect_error("adress" "address, undefined, thread")
configure(-DECSCOPE_SANITIZERS=address,thread)
expect_error("address and thread")

# An option that does not exist, such as a misspelled one, is not ignored.
configure(-DECSCOPE_NO_EXISTE=ON)
expect_targets(HAS ecscope_core)
expect_output("ECSCOPE_NO_EXISTE" "ECSCOPE_BUILD_TESTS" "ECSCOPE_ENABLE_ECS")
if(NOT output MATCHES "CMake Warning")
  message(SEND_ERROR "[${arguments}] CMake should have warned and did not:\n${output}")
endif()
