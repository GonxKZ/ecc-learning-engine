# Compiles a program against the installed module graphics. check_package.cmake
# builds it, with -D PROGRAM=<source file>.
cmake_minimum_required(VERSION 3.25)
project(UsesEcscopeGraphics LANGUAGES CXX)

find_package(ECScope CONFIG REQUIRED COMPONENTS graphics)

add_executable(uses_ecscope_graphics "${PROGRAM}")
target_link_libraries(uses_ecscope_graphics PRIVATE ECScope::graphics)
