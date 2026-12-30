# stb_image 2.34 and stb_image_write 1.19, to read and write PNG files. Their
# license is in third_party/licenses/stb.md.
include(FetchContent)
FetchContent_Declare(stb
  GIT_REPOSITORY https://github.com/nothings/stb.git
  GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7 # v2.34 of stb_image
  SYSTEM)
FetchContent_MakeAvailable(stb)

add_library(stb INTERFACE)
target_include_directories(stb SYSTEM INTERFACE "${stb_SOURCE_DIR}")
