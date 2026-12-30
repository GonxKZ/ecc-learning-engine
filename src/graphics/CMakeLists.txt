# The headers that are only for this module are listed to check their format.
ecscope_add_library(graphics OFF_BY_DEFAULT
  SOURCES
    camera.cpp
    detail/rotation.hpp
    entities.cpp
    image.cpp
    opengl/device.cpp
    opengl/glad.cpp
    opengl/gpu_timer.cpp
    opengl/gpu_timer.hpp
    opengl/messages.cpp
    opengl/messages.hpp
    opengl/shader.cpp
    opengl/shader.hpp
    renderer2d.cpp
    shaders/shapes.hpp
    window.cpp
  HEADERS
    graphics/camera.hpp
    graphics/color.hpp
    graphics/device.hpp
    graphics/entities.hpp
    graphics/error.hpp
    graphics/image.hpp
    graphics/renderer2d.hpp
    graphics/size.hpp
    graphics/sprite.hpp
    graphics/window.hpp
  MODULES core memory ecs)
if(NOT TARGET ecscope_graphics)
  return()
endif()

include(dependencies/glad)
include(dependencies/glfw)
include(dependencies/stb)
target_link_libraries(ecscope_graphics PRIVATE glfw "$<BUILD_INTERFACE:glad>" "$<BUILD_INTERFACE:stb>")

# Whoever uses the installed library has to link to GLFW too, so it goes in the
# same package. It has its own folder to not be taken for that of the system.
if(PROJECT_IS_TOP_LEVEL)
  install(TARGETS glfw EXPORT ECScopeTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}/ecscope")
endif()
