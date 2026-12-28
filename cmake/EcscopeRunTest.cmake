# What the tests of ecscope_add_run_test() execute: runs a program and checks
# how it ends and what it writes.
#
#   cmake -D PROGRAM=<program> -D FAILS=<ON|OFF> -D OUTPUT=<regular expressions>
#         -P EcscopeRunTest.cmake
cmake_minimum_required(VERSION 3.25)

execute_process(COMMAND "${PROGRAM}" RESULT_VARIABLE code OUTPUT_VARIABLE output ERROR_VARIABLE output)
if(FAILS AND code EQUAL 0)
  message(SEND_ERROR "It should have failed and it ended with 0")
elseif(NOT FAILS AND NOT code EQUAL 0)
  message(SEND_ERROR "It should have ended with 0 and it ended with ${code}")
endif()
foreach(expression IN LISTS OUTPUT)
  if(NOT output MATCHES "${expression}")
    message(SEND_ERROR "Its output should match: ${expression}")
  endif()
endforeach()
message("${PROGRAM} wrote:\n${output}")
