# Checks of the build itself.

add_test(NAME build.licenses
  COMMAND "${CMAKE_COMMAND}" -D "SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/check_licenses.cmake")

if(NOT ECSCOPE_SANITIZERS)
  include(dependencies/googletest)
  FetchContent_GetProperties(googletest SOURCE_DIR googletest_dir)
  add_test(NAME build.options
    COMMAND "${CMAKE_COMMAND}"
      -D "SOURCE_DIR=${PROJECT_SOURCE_DIR}"
      -D "WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/check_options"
      -D "GENERATOR=${CMAKE_GENERATOR}"
      -D "CXX=${CMAKE_CXX_COMPILER}"
      -D "GOOGLETEST_DIR=${googletest_dir}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/check_options.cmake")
  if(TARGET ecscope_minimal)
    add_test(NAME build.package
      COMMAND "${CMAKE_COMMAND}"
        -D "SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        -D "BUILD_DIR=${PROJECT_BINARY_DIR}"
        -D "CONFIG=$<CONFIG>"
        -D "WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/check_package"
        -D "GENERATOR=${CMAKE_GENERATOR}"
        -D "CXX=${CMAKE_CXX_COMPILER}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/check_package.cmake")
  endif()
endif()

# With a sanitizer on, a program with the error that it looks for has to fail.
# If it did not, the other tests would be passing without being watched.
function(add_broken_program name sanitizer message)
  if(ECSCOPE_SANITIZERS MATCHES "${sanitizer}")
    ecscope_add_program(ecscope_${name} built SOURCES broken_programs/${name}.cpp)
    ecscope_add_run_test(build.${sanitizer}_sanitizer ecscope_${name} FAILS OUTPUT "${message}")
  endif()
endfunction()
add_broken_program(out_of_range address "AddressSanitizer: heap-buffer-overflow")
add_broken_program(integer_overflow undefined "signed integer overflow")
add_broken_program(data_race thread "ThreadSanitizer: data race")
