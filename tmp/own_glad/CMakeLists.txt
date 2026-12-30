# A program that already draws with OpenGL 3.3, loaded by a glad of its own.
cmake_minimum_required(VERSION 3.25)
project(OwnGlad LANGUAGES C CXX)
find_package(ECScope CONFIG REQUIRED COMPONENTS graphics)
add_library(glad STATIC "${GLAD}/src/gl.c")
target_include_directories(glad PUBLIC "${GLAD}/include")
add_executable(own_glad main.cpp)
target_link_libraries(own_glad PRIVATE glad ECScope::graphics)
