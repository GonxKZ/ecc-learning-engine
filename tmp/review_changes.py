"""The changes that the review says that no test notices, and the rest of the calls that choose the window."""

DEVICE, IMAGE, RENDERER, SPRITE = "opengl/device.cpp", "image.cpp", "renderer2d.cpp", "../../include/ecscope/graphics/sprite.hpp"

REVIEW = [
    ("remembers the vertices by the number of OpenGL", DEVICE, "change(vertex_array.buffers[slot], vertices, [&] {",
     "change(vertex_array.buffers[slot], VertexBufferSlot{.buffer = {buffer->name}, .offset = vertices.offset}, [&] {"),
    ("remembers the indices by the number of OpenGL", DEVICE, "change(vertex_array.indices, requested.indices,",
     "change(vertex_array.indices, BufferHandle{buffer->name},"),
    ("remembers the uniforms by the number of OpenGL", DEVICE, "change(bound.uniforms[slot], uniform, [&] {",
     "change(bound.uniforms[slot], UniformSlot{.buffer = {buffer->name}, .offset = uniform.offset, .size = uniform.size}, [&] {"),
    ("creates a buffer in the last window", DEVICE, "    impl_->make_current();\n    forget_errors();\n    GLuint name = 0;\n    glCreateBuffers",
     "    forget_errors();\n    GLuint name = 0;\n    glCreateBuffers"),
    ("writes a buffer in the last window", DEVICE, "    impl_->make_current();\n    glNamedBufferSubData", "    glNamedBufferSubData"),
    ("creates a layout in the last window", DEVICE, "    impl_->make_current();\n    GLuint name = 0;\n    glCreateVertexArrays",
     "    GLuint name = 0;\n    glCreateVertexArrays"),
    ("draws in the last window", DEVICE, "    make_current();\n    const opengl::Shader* const shader", "    const opengl::Shader* const shader"),
    ("ends the frame of the last window", DEVICE, "    impl_->make_current();\n    impl_->timer.end_frame();", "    impl_->timer.end_frame();"),
    ("destroys a buffer in the last window", DEVICE, "    impl_->make_current();\n    glDeleteBuffers(1, &found->second.name);",
     "    glDeleteBuffers(1, &found->second.name);"),
    ("destroys a shader in the last window", DEVICE, "    impl_->make_current();\n    glDeleteProgram(found->second.program);",
     "    glDeleteProgram(found->second.program);"),
    ("destroys a texture in the last window", DEVICE, "    impl_->make_current();\n    glDeleteTextures(1, &found->second);",
     "    glDeleteTextures(1, &found->second);"),
    ("does not look at whether the file was closed well", IMAGE, "    stream.close();\n", ""),
    ("clear() forgets the opacity of its color", DEVICE, "channel(color.b), channel(color.a));", "channel(color.b), 1.0f);"),
    ("the row of a part of a texture is divided by the width", SPRITE, "static_cast<f32>(y) / texture_height", "static_cast<f32>(y) / texture_width"),
    ("a turned shape does not come in from above", RENDERER, "std::abs(shape.right.y) + std::abs(shape.up.y)", "std::abs(shape.up.y)"),
]
OTHER_WINDOW = [
    ("creates a shader in the last window", DEVICE, "    impl_->make_current();\n    auto shader = opengl::compile_shader", "    auto shader = opengl::compile_shader"),
    ("creates a texture in the last window", DEVICE, "    impl_->make_current();\n    forget_errors();\n    GLuint name = 0;\n    glCreateTextures",
     "    forget_errors();\n    GLuint name = 0;\n    glCreateTextures"),
    ("begins the frame of the last window", DEVICE, "void Device::begin_frame() {\n    impl_->make_current();\n", "void Device::begin_frame() {\n"),
    ("clears the last window", DEVICE, "void Device::clear(Color color) {\n    impl_->make_current();\n", "void Device::clear(Color color) {\n"),
    ("reads the last window", DEVICE, "Image Device::read_pixels() {\n    impl_->make_current();\n", "Image Device::read_pixels() {\n"),
    ("asks the last window for its OpenGL", DEVICE, "    make_current(*window);\n    const int version", "    const int version"),
]
