# platform.cpp and the headers memory.hpp, platform.hpp and platform_linux.hpp
# of this module are not here because only the second ECS core uses them, and
# that core is not built.
ecscope_add_library(core
  SOURCES id.cpp log.cpp time.cpp
  HEADERS
    core/id.hpp
    core/log.hpp
    core/result.hpp
    core/string_utils.hpp
    core/time.hpp
    core/types.hpp
    ecscope.hpp)
