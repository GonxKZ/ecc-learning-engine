cmake_minimum_required(VERSION 3.25)

project(ECScope
  VERSION 0.1.0
  DESCRIPTION "An entity-component-system engine to read, run and measure"
  HOMEPAGE_URL "https://github.com/GonxKZ/ecc-learning-engine"
  LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(EcscopeOptions)
include(EcscopeTargets)
include(EcscopePackage)

if(PROJECT_IS_TOP_LEVEL)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
endif()
if(ECSCOPE_BUILD_TESTS)
  enable_testing()
endif()

# A folder joins the build by having a CMakeLists.txt. Nothing has to be added
# to this file.
ecscope_add_folders("src/*")
ecscope_check_modules()
ecscope_add_folders("src/app/*")
if(ECSCOPE_BUILD_TESTS)
  ecscope_add_folders("tests")
endif()
if(ECSCOPE_BUILD_BENCHMARKS)
  ecscope_add_folders("benchmarks/*")
endif()
if(ECSCOPE_BUILD_EXAMPLES)
  ecscope_add_folders("examples")
endif()
ecscope_add_folders("lessons")

ecscope_check_options()
ecscope_write_file_list()
if(PROJECT_IS_TOP_LEVEL)
  ecscope_install_package()
endif()
