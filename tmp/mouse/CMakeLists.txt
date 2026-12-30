# The code of the guide for the mouse, against the installed package.
cmake_minimum_required(VERSION 3.25)
project(Mouse LANGUAGES CXX)
find_package(ECScope CONFIG REQUIRED COMPONENTS graphics)
add_executable(mouse main.cpp)
target_link_libraries(mouse PRIVATE ${LIBRARIES})
