ecscope_add_library(memory
  SOURCES arena.cpp memory_tracker.cpp pool.cpp
  HEADERS
    memory/allocation.hpp
    memory/arena.hpp
    memory/lockfree.hpp
    memory/memory_tracker.hpp
    memory/pool.hpp
  MODULES core
  LIBRARIES ${CMAKE_DL_LIBS})
