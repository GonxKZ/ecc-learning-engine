ecscope_add_test(memory
  SOURCES
    arena_test.cpp
    lockfree_test.cpp
    memory_guide_test.cpp
    memory_tracker_test.cpp
    pmr_test.cpp
    pool_test.cpp
    used_by_other_modules_test.cpp
  MODULES memory)

ecscope_add_test(memory_operator_new
  SOURCES operator_new_test.cpp
  MODULES memory)

# The example of the tracker is compiled here too, because the sanitizers run
# without the examples.
ecscope_add_program(ecscope_memory_tracking_example built
  SOURCES "${PROJECT_SOURCE_DIR}/examples/intermediate/memory-tracking.cpp"
  MODULES memory)
if(built)
  add_test(NAME memory.tracking_example
    COMMAND "${CMAKE_COMMAND}"
      -D "PROGRAM=$<TARGET_FILE:ecscope_memory_tracking_example>"
      -D "FOLDER=${CMAKE_CURRENT_BINARY_DIR}/tracking_example"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/check_tracking_example.cmake")
  set_tests_properties(memory.tracking_example PROPERTIES TIMEOUT 600)
endif()

ecscope_add_program(ecscope_memory_probe built
  SOURCES probe.cpp
  MODULES memory)
