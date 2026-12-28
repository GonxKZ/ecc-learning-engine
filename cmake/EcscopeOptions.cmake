# The options of the project. Each module adds its own, ECSCOPE_ENABLE_<MODULE>,
# in ecscope_add_library().

# ecscope_option(<name> <description> <ON|OFF>)
# Like option(), and remembers the name for ecscope_check_options().
macro(ecscope_option name description default)
  option(${name} "${description}" ${default})
  set_property(GLOBAL APPEND PROPERTY ECSCOPE_OPTIONS ${name})
endmacro()

ecscope_option(ECSCOPE_BUILD_TESTS "Build the tests; downloads GoogleTest" ${PROJECT_IS_TOP_LEVEL})
ecscope_option(ECSCOPE_BUILD_BENCHMARKS "Build the measurements; downloads Google Benchmark" OFF)
ecscope_option(ECSCOPE_BUILD_EXAMPLES "Build the examples" OFF)
ecscope_option(ECSCOPE_ENABLE_ALL "Build every module, even those that are off" OFF)

# The sanitizers also have to reach GoogleTest, or AddressSanitizer reports
# errors that do not exist in the containers that cross from one side to the
# other. That is why they are set for the whole build and not for each target.
set(ECSCOPE_SANITIZERS "" CACHE STRING "Comma-separated list of: address, undefined, thread")
set_property(GLOBAL APPEND PROPERTY ECSCOPE_OPTIONS ECSCOPE_SANITIZERS)
if(ECSCOPE_SANITIZERS)
  string(REPLACE "," ";" ecscope_sanitizers "${ECSCOPE_SANITIZERS}")
  foreach(sanitizer IN LISTS ecscope_sanitizers)
    if(NOT sanitizer MATCHES "^(address|undefined|thread)$")
      message(FATAL_ERROR "ECSCOPE_SANITIZERS does not know '${sanitizer}'. It takes: address, undefined, thread")
    endif()
  endforeach()
  if("address" IN_LIST ecscope_sanitizers AND "thread" IN_LIST ecscope_sanitizers)
    message(FATAL_ERROR "ECSCOPE_SANITIZERS cannot join address and thread: the compiler supports only one of them at a time")
  endif()
  # Undefined behaviour ends the program. By default it only prints a message
  # and a test that has it would pass.
  add_compile_options(-fsanitize=${ECSCOPE_SANITIZERS} -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${ECSCOPE_SANITIZERS})
endif()

# Warns about every ECSCOPE_* in the cache that is not an option: misspelled
# ones and those of other versions would otherwise be ignored in silence.
function(ecscope_check_options)
  get_property(options GLOBAL PROPERTY ECSCOPE_OPTIONS)
  list(SORT options)
  list(JOIN options "\n  " known)
  get_cmake_property(variables CACHE_VARIABLES)
  foreach(variable IN LISTS variables)
    if(variable MATCHES "^ECSCOPE_" AND NOT variable IN_LIST options)
      message(WARNING "${variable}=${${variable}} has no effect: ECScope has no such option. It has:\n  ${known}")
    endif()
  endforeach()
endfunction()
