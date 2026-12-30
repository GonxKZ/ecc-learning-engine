# Runs the example of the memory tracker, and checks the figures that it writes
# on the screen and in its files. The example loads 4 arrays, forgets 10 bullets
# and releases everything else.
#
#   cmake -D PROGRAM=<program> -D FOLDER=<where the files go> -P check_tracking_example.cmake
cmake_minimum_required(VERSION 3.25)

function(check description found expected)
  if(NOT found STREQUAL expected)
    message(SEND_ERROR "${description}: ${found}, and it should be ${expected}")
  endif()
endfunction()

# read_table(<file> <header> <rows>)
# Leaves in <rows> the lines after the header, if all of them have as many
# values as the header has names. The commas become slashes, because a list of
# CMake cannot have other lists inside.
function(read_table file header rows)
  file(STRINGS "${FOLDER}/${file}" lines)
  list(POP_FRONT lines first)
  check("The header of ${file}" "${first}" "${header}")
  string(REPLACE "," ";" names "${header}")
  list(LENGTH names expected)
  foreach(line IN LISTS lines)
    string(REPLACE "," ";" values "${line}")
    list(LENGTH values found)
    check("The values in a line of ${file}" ${found} ${expected})
  endforeach()
  string(REPLACE "," "/" lines "${lines}")
  set(${rows} ${lines} PARENT_SCOPE)
endfunction()

file(REMOVE_RECURSE "${FOLDER}")
file(MAKE_DIRECTORY "${FOLDER}")
execute_process(COMMAND "${PROGRAM}" "${FOLDER}" RESULT_VARIABLE code OUTPUT_VARIABLE output ERROR_VARIABLE output)
message("${PROGRAM} wrote:\n${output}")
check("The program ended with" "${code}" 0)

# The arrays have 16000, 3996, 1048576 and 88200 bytes. Each bullet takes a block
# of 24, and only needs 20.
if(NOT output MATCHES "14 allocations are alive and take 1157012 bytes, 40 of them of padding:")
  message(SEND_ERROR "It should have counted the 4 arrays and the 10 bullets")
endif()

# The leaks are the forgotten bullets, and no other. The log says the same when
# the tracker is shut down.
if(NOT output MATCHES "The level is over and 10 allocations are still alive:")
  message(SEND_ERROR "It should have found 10 leaks")
endif()
string(REGEX MATCHALL "\n  20 bytes of bullets, from [0-9.]+ seconds ago" leaks "${output}")
list(LENGTH leaks count)
check("The leaks that it describes" ${count} 10)
if(NOT output MATCHES "Memory tracker: 10 allocations are still alive")
  message(SEND_ERROR "The log should say that 10 allocations are still alive")
endif()
string(REGEX MATCHALL "  20 bytes at 0x[0-9a-f]+ from bullets " leaks "${output}")
list(LENGTH leaks count)
check("The leaks that the log describes" ${count} 10)
if(NOT output MATCHES "takes ([0-9.]+) times as long" OR NOT CMAKE_MATCH_1 GREATER 0)
  message(SEND_ERROR "It should have compared the time with and without the tracker")
endif()

# memory.json: everything that it counts is in the total, in a category and in a
# size. No figure of the total can be zero, because the example gives a value to
# all of them.
file(READ "${FOLDER}/memory.json" json)
string(JSON total GET "${json}" total)
string(JSON last LENGTH "${total}")
math(EXPR last "${last} - 1")
foreach(i RANGE ${last})
  string(JSON name MEMBER "${total}" ${i})
  string(JSON value GET "${total}" ${name})
  if(NOT value GREATER 0)
    message(SEND_ERROR "In the total, ${name} is ${value}")
  endif()
endforeach()
string(JSON alive GET "${total}" current_allocations)
check("The allocations that are alive" ${alive} 14)
string(JSON untracked GET "${json}" untracked_allocations)
check("The allocations that were not tracked" ${untracked} 0)

foreach(part IN ITEMS "categories/current_allocations" "categories/current_allocated" "sizes/allocations")
  string(REGEX MATCH "(.*)/(.*)" part "${part}")
  set(list ${CMAKE_MATCH_1})
  set(member ${CMAKE_MATCH_2})
  string(JSON last LENGTH "${json}" ${list})
  math(EXPR last "${last} - 1")
  set(sum 0)
  foreach(i RANGE ${last})
    string(JSON value GET "${json}" ${list} ${i} ${member})
    math(EXPR sum "${sum} + ${value}")
  endforeach()
  if(member STREQUAL "current_allocated")
    string(JSON expected GET "${total}" current_allocated)
  else()
    set(expected ${alive})
  endif()
  check("The sum of ${member} in ${list}" ${sum} ${expected})
endforeach()

# memory_timeline.csv: what has been allocated and not released is what is alive.
read_table(memory_timeline.csv
  "start_time,end_time,allocations,deallocations,bytes_allocated,bytes_deallocated,peak_usage" rows)
set(allocations 0)
set(bytes 0)
foreach(row IN LISTS rows)
  string(REPLACE "/" ";" row "${row}")
  list(GET row 2 allocated)
  list(GET row 3 released)
  list(GET row 4 bytes_allocated)
  list(GET row 5 bytes_released)
  math(EXPR allocations "${allocations} + ${allocated} - ${released}")
  math(EXPR bytes "${bytes} + ${bytes_allocated} - ${bytes_released}")
endforeach()
check("What the timeline leaves alive" ${allocations} ${alive})
string(JSON expected GET "${total}" current_allocated)
check("The bytes that the timeline leaves alive" ${bytes} ${expected})

# memory_heat_map.csv: the three arrays that the frames use.
read_table(memory_heat_map.csv "address,size,access_count,last_access_time,temperature,category" rows)
list(LENGTH rows count)
check("The places of the heat map" ${count} 3)
foreach(row IN LISTS rows)
  if(NOT row MATCHES "^0x[0-9a-f]+/[1-9][0-9]*/(5|10)/[0-9.]+/(0\\.[0-9]*[1-9][0-9]*|1\\.000)/[A-Z][A-Za-z_]+$")
    message(SEND_ERROR "A line of the heat map is not as it should: ${row}")
  endif()
endforeach()
