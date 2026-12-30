# A project that already has a target with one of these names, and includes the engine.
cmake_minimum_required(VERSION 3.25)
project(Parent LANGUAGES CXX)
add_library(${NAME} INTERFACE)
add_subdirectory("${ENGINE}" engine)
