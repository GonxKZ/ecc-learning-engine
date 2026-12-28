# The functions of OpenGL 4.5, which the program has to ask the driver for when
# it starts. third_party/glad/include/glad/gl.h declares and loads them. glad
# 2.0.8 wrote that file, and it is not edited by hand:
#
#   uvx --from glad2==2.0.8 glad --api gl:core=4.5 --extensions "" --reproducible \
#     --out-path third_party/glad c --header-only
#
# Its license is in third_party/licenses/glad.md.
add_library(glad INTERFACE)
target_include_directories(glad SYSTEM INTERFACE "${PROJECT_SOURCE_DIR}/third_party/glad/include")
