# How each part of the project is declared. A module, a program, a group of
# tests, of measurements or an example is one call to one of these functions in
# the CMakeLists.txt of its folder. Sources are relative to that folder.

include(GNUInstallDirs)

# ecscope_add_folders(<pattern>)
# Adds every folder that matches the pattern and has a CMakeLists.txt.
function(ecscope_add_folders pattern)
  file(GLOB files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${pattern}/CMakeLists.txt")
  foreach(file IN LISTS files)
    cmake_path(GET file PARENT_PATH folder)
    add_subdirectory("${folder}")
  endforeach()
endfunction()

# ecscope_add_library(<module>
#   [OFF_BY_DEFAULT]        the module is only built when it is asked for
#   SOURCES <file>...
#   HEADERS <file>...       public headers, relative to include/ecscope
#   [MODULES <module>...]   other modules it needs
#   [PACKAGES <name>...]    what find_package() has to find, both here and in
#                           the projects that use the installed library
#   [LIBRARIES <target>...] what it links to
# )
# Declares the option ECSCOPE_ENABLE_<MODULE> and, when it is on, the library
# ecscope_<module>, which others link to as ECScope::<module>. Whoever links to
# it gets the macro ECSCOPE_HAS_<MODULE>.
function(ecscope_add_library module)
  cmake_parse_arguments(PARSE_ARGV 1 arg "OFF_BY_DEFAULT" "" "SOURCES;HEADERS;MODULES;PACKAGES;LIBRARIES")
  ecscope_check_arguments("${arg_UNPARSED_ARGUMENTS}")
  string(TOUPPER "${module}" upper)

  set(default ON)
  if(arg_OFF_BY_DEFAULT)
    set(default OFF)
  endif()
  ecscope_option(ECSCOPE_ENABLE_${upper} "Build the module ${module}" ${default})
  if(NOT ECSCOPE_ENABLE_${upper} AND NOT ECSCOPE_ENABLE_ALL)
    return()
  endif()
  set_property(GLOBAL APPEND PROPERTY ECSCOPE_MODULES ${module})
  set_property(GLOBAL PROPERTY ECSCOPE_MODULES_NEEDED_BY_${module} ${arg_MODULES})

  # GLOBAL, because the programs and the tests are in other folders and link to
  # these packages through the module.
  foreach(package IN LISTS arg_PACKAGES)
    find_package(${package} REQUIRED GLOBAL)
    set_property(GLOBAL APPEND PROPERTY ECSCOPE_PACKAGES ${package})
  endforeach()

  set(target ecscope_${module})
  list(TRANSFORM arg_HEADERS PREPEND "${PROJECT_SOURCE_DIR}/include/ecscope/")
  list(TRANSFORM arg_MODULES PREPEND "ECScope::")
  add_library(${target} ${arg_SOURCES})
  add_library(ECScope::${module} ALIAS ${target})
  target_sources(${target} PUBLIC
    FILE_SET HEADERS BASE_DIRS "${PROJECT_SOURCE_DIR}/include" FILES ${arg_HEADERS})
  target_link_libraries(${target} PUBLIC ${arg_MODULES} ${arg_LIBRARIES})
  target_compile_features(${target} PUBLIC cxx_std_20)
  target_compile_definitions(${target} INTERFACE ECSCOPE_HAS_${upper})
  # The target all_verify_interface_header_sets compiles each public header on
  # its own.
  set_target_properties(${target} PROPERTIES EXPORT_NAME ${module} VERIFY_INTERFACE_HEADER_SETS ON)
  ecscope_compile_as_ours(${target})
endfunction()

# ecscope_add_app(<name> SOURCES <file>... [MODULES <module>...])
# The program ecscope_<name>, which is also installed.
function(ecscope_add_app name)
  ecscope_add_program(ecscope_${name} built ${ARGN})
  if(built)
    target_compile_definitions(ecscope_${name} PRIVATE ECSCOPE_VERSION="${PROJECT_VERSION}")
    install(TARGETS ecscope_${name} RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
  endif()
endfunction()

# ecscope_add_test(<name> SOURCES <file>... [MODULES <module>...])
# The program ecscope_<name>_tests, written with GoogleTest. ctest runs each of
# its tests on its own.
function(ecscope_add_test name)
  ecscope_add_program(ecscope_${name}_tests built ${ARGN})
  if(built)
    include(dependencies/googletest)
    include(GoogleTest)
    target_link_libraries(ecscope_${name}_tests PRIVATE GTest::gtest_main)
    # The program is asked for its tests when ctest starts and not while it is
    # being built, where five seconds is all it would get. The other limit is
    # there to notice a test that hangs, not a slow one.
    gtest_discover_tests(ecscope_${name}_tests
      TEST_PREFIX "${name}."
      DISCOVERY_MODE PRE_TEST
      DISCOVERY_TIMEOUT 120
      PROPERTIES TIMEOUT 600)
  endif()
endfunction()

# ecscope_add_run_test(<name> <target> [FAILS] OUTPUT <regular expression>...)
# A test that runs a program. The program has to end with 0, or with anything
# else if FAILS is given, and what it writes has to match every expression.
function(ecscope_add_run_test name target)
  cmake_parse_arguments(PARSE_ARGV 2 arg "FAILS" "" "OUTPUT")
  ecscope_check_arguments("${arg_UNPARSED_ARGUMENTS}")
  add_test(NAME ${name}
    COMMAND "${CMAKE_COMMAND}"
      -D "PROGRAM=$<TARGET_FILE:${target}>"
      -D "FAILS=${arg_FAILS}"
      -D "OUTPUT=${arg_OUTPUT}"
      -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/EcscopeRunTest.cmake")
  set_tests_properties(${name} PROPERTIES TIMEOUT 600)
endfunction()

# ecscope_add_benchmark(<name> SOURCES <file>... [MODULES <module>...])
# The program ecscope_<name>_benchmarks, written with Google Benchmark.
function(ecscope_add_benchmark name)
  ecscope_add_program(ecscope_${name}_benchmarks built ${ARGN})
  if(built)
    include(dependencies/benchmark)
    target_link_libraries(ecscope_${name}_benchmarks PRIVATE benchmark::benchmark_main)
  endif()
endfunction()

# ecscope_add_example(<name> SOURCES <file>... [MODULES <module>...])
# The program ecscope_example_<name>.
function(ecscope_add_example name)
  ecscope_add_program(ecscope_example_${name} built ${ARGN})
endfunction()

# Stops when an enabled module needs another one that is off.
function(ecscope_check_modules)
  get_property(modules GLOBAL PROPERTY ECSCOPE_MODULES)
  foreach(module IN LISTS modules)
    get_property(needed GLOBAL PROPERTY ECSCOPE_MODULES_NEEDED_BY_${module})
    foreach(other IN LISTS needed)
      if(NOT other IN_LIST modules)
        string(TOUPPER "${module}" upper)
        string(TOUPPER "${other}" upper_other)
        message(FATAL_ERROR
          "The module ${module} needs ${other}, which is off. "
          "Set ECSCOPE_ENABLE_${upper_other}=ON or ECSCOPE_ENABLE_${upper}=OFF.")
      endif()
    endforeach()
  endforeach()
endfunction()

# Writes the files that the project compiles, one per line, for the tools that
# check them. The repository still has code that is not built, and that code
# must not be checked.
function(ecscope_write_file_list)
  get_property(files GLOBAL PROPERTY ECSCOPE_FILES)
  list(REMOVE_DUPLICATES files)
  list(SORT files)
  list(JOIN files "\n" lines)
  file(WRITE "${PROJECT_BINARY_DIR}/ecscope_files.txt" "${lines}\n")
endfunction()

# The rest is what the functions above share.

# Adds the program <target> if the modules it needs are on, and leaves in the
# variable <built> whether it did.
function(ecscope_add_program target built)
  cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "SOURCES;MODULES")
  ecscope_check_arguments("${arg_UNPARSED_ARGUMENTS}")
  get_property(modules GLOBAL PROPERTY ECSCOPE_MODULES)
  set(missing ${arg_MODULES})
  list(REMOVE_ITEM missing ${modules})
  if(missing)
    list(JOIN missing ", " missing)
    message(STATUS "${target} is not built: it needs ${missing}")
    set(${built} OFF PARENT_SCOPE)
    return()
  endif()
  list(TRANSFORM arg_MODULES PREPEND "ECScope::")
  add_executable(${target} ${arg_SOURCES})
  target_link_libraries(${target} PRIVATE ${arg_MODULES})
  ecscope_compile_as_ours(${target})
  set(${built} ON PARENT_SCOPE)
endfunction()

# What the code of the project is compiled with, and that of the dependencies
# is not.
function(ecscope_compile_as_ours target)
  target_compile_features(${target} PRIVATE cxx_std_20)
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  if(NOT MSVC)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()

  get_target_property(files ${target} SOURCES)
  list(TRANSFORM files PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/" REGEX "^[^/]")
  get_target_property(headers ${target} HEADER_SET)
  if(headers)
    list(APPEND files ${headers})
  endif()
  foreach(file IN LISTS files)
    file(RELATIVE_PATH file "${PROJECT_SOURCE_DIR}" "${file}")
    set_property(GLOBAL APPEND PROPERTY ECSCOPE_FILES "${file}")
  endforeach()
endfunction()

function(ecscope_check_arguments unknown)
  if(unknown)
    message(FATAL_ERROR "Unknown arguments in ${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt: ${unknown}")
  endif()
endfunction()
