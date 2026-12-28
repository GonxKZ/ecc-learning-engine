ecscope_add_library(graphics OFF_BY_DEFAULT
  SOURCES
    opengl/device.cpp
    opengl/glad.cpp
    opengl/gpu_timer.cpp
    opengl/messages.cpp
    opengl/shader.cpp
    window.cpp
  HEADERS
    graphics/color.hpp
    graphics/device.hpp
    graphics/error.hpp
    graphics/image.hpp
    graphics/size.hpp
    graphics/window.hpp
  MODULES core memory ecs)
if(NOT TARGET ecscope_graphics)
  return()
endif()

include(dependencies/glad)
include(dependencies/glfw)
target_link_libraries(ecscope_graphics PRIVATE glfw "$<BUILD_INTERFACE:glad>")

# Whoever uses the installed library has to link to GLFW too, so it goes in the
# same package. It has its own folder to not be taken for that of the system.
if(PROJECT_IS_TOP_LEVEL)
  install(TARGETS glfw EXPORT ECScopeTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}/ecscope")
endif()
