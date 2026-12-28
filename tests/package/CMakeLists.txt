# A project of its own that uses the installed library, as any other would.
# The test build.package compiles and runs it.
cmake_minimum_required(VERSION 3.25)
project(UsesECScope LANGUAGES CXX)

find_package(ECScope 0.1 CONFIG REQUIRED COMPONENTS ecs)

add_executable(uses_ecscope main.cpp)
target_link_libraries(uses_ecscope PRIVATE ECScope::ecs)
