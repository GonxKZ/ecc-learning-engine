"""Breaks the graphics module in one place at a time and runs its tests. Some test has to fail every time.

mutate.py <shard> <number of shards>
"""

import re
import subprocess
import sys
from pathlib import Path

SOURCES = Path("src/graphics")
RENDERER, ENTITIES, CAMERA, SHADER = "renderer2d.cpp", "entities.cpp", "camera.cpp", "shaders/shapes.hpp"
DEVICE, WINDOW, IMAGE = "opengl/device.cpp", "window.cpp", "image.cpp"
COMPILER, TIMER, MESSAGES = "opengl/shader.cpp", "opengl/gpu_timer.cpp", "opengl/messages.cpp"

SORT = "std::ranges::stable_sort(shapes, {}, &Shape::z_order);"
CHANGES = [
    # The 2D renderer
    ("leaves out what is further than 2,000 units", RENDERER,
     "    ++submitted;\n", "    ++submitted;\n    if (std::abs(shape.center.x) > 2000.0f || std::abs(shape.center.y) > 2000.0f) return;\n"),
    ("does not leave out what is not seen", RENDERER,
     "std::abs(shape.center.x) - reach_x < 1.0f && std::abs(shape.center.y) - reach_y < 1.0f &&", "std::isfinite(shape.center.x + shape.center.y) &&"),
    ("sorts by texture before depth", RENDERER, SORT,
     "std::ranges::stable_sort(shapes, [](const Shape& a, const Shape& b) { return a.texture.id != b.texture.id ? a.texture.id < b.texture.id : a.z_order < b.z_order; });"),
    ("does not sort", RENDERER, SORT, ""),
    ("loses the order of those with the same depth", RENDERER, SORT, "std::ranges::sort(shapes, {}, &Shape::z_order);"),
    ("a batch for each shape", RENDERER, "if (!fits) batches", "if (!fits || fits) batches"),
    ("one batch for all the textures", RENDERER, "if (!fits) batches", "if (batches.empty() && !fits) batches"),
    ("takes the camera away after the scale", RENDERER, "return of_vector(place - position);", "return of_vector(place) - of_vector(position);"),
    ("a circle is a square", RENDERER, ".kind = Kind::Circle", ".kind = Kind::Plain"),
    ("a line can be thinner than a pixel", RENDERER, "std::max(thickness, impl_->pixel)", "thickness"),
    ("draws infinite sizes", RENDERER, " &&\n           std::isfinite(reach_x + reach_y)", ""),
    ("admits a depth that is not a number", RENDERER, " && !std::isnan(z_order)", ""),
    ("does not mix the colors", RENDERER, ".blend = true", ".blend = false"),
    ("does not flip upside down", RENDERER, "if (sprite.flip_vertical) std::swap(upper_left.y, lower_right.y);", ""),
    ("draws with destroyed textures", RENDERER, "shape.texture && !device->has_texture(shape.texture)", "false"),
    ("draws what is not visible", RENDERER, "if (!sprite.visible) return;", ""),
    ("keeps the shapes of the camera before", RENDERER, "    impl_->shapes.clear();\n", ""),
    ("turns the other way", RENDERER, "const detail::Rotation rotation(transform.rotation);", "const detail::Rotation rotation(-transform.rotation);"),
    ("the last active camera is used", ENTITIES, "(found && first < entity)", "(found && entity < first)"),
    ("a camera that is not active is used", ENTITIES, "!camera.active || ", ""),
    ("does not sort the entities", ENTITIES,
     "    std::ranges::sort(entities, [](const Visible& a, const Visible& b) { return a.entity < b.entity; });\n", ""),
    ("y grows upwards in the window", CAMERA, "center.y - from_center.y", "center.y + from_center.y"),
    ("the camera does not turn on the way back", CAMERA, "detail::Rotation(rotation).apply(from_center / zoom)", "from_center / zoom"),
    ("the images are upside down", SHADER, "mix(uv.w, uv.y, side.y)", "mix(uv.y, uv.w, side.y)"),
    # The OpenGL engine
    ("a part of a uniform buffer can be too small", DEVICE, "available < size || ", ""),
    ("a part of a uniform buffer can go past its end", DEVICE, "available > after_offset || ", ""),
    ("does not look at the alignment", DEVICE, " || uniform.offset % info.uniform_alignment != 0", ""),
    ("a part of a uniform buffer can begin after its end", DEVICE, "buffer->size - std::min(uniform.offset, buffer->size)", "buffer->size - uniform.offset"),
    ("ignores the offset of a uniform buffer", DEVICE,
     "static_cast<GLintptr>(uniform.offset),\n                              static_cast<GLsizeiptr>(available)", "0,\n                              static_cast<GLsizeiptr>(available)"),
    ("the indices are only set once", DEVICE, "        change(vertex_array.indices, requested.indices,",
     "        if (!vertex_array.indices) change(vertex_array.indices, requested.indices,"),
    ("the vertices are only set once", DEVICE, "        change(vertex_array.buffers[slot], vertices, [&] {",
     "        if (!vertex_array.buffers[slot]) change(vertex_array.buffers[slot], vertices, [&] {"),
    ("does not look at the size of the window", DEVICE,
     "    glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));\n", "    static_cast<void>(width);\n    static_cast<void>(height);\n"),
    ("a destroyed buffer stays", DEVICE, "    glDeleteBuffers(1, &found->second.name);\n", ""),
    ("a destroyed texture stays", DEVICE, "    glDeleteTextures(1, &found->second);\n", ""),
    ("a destroyed shader stays", DEVICE, "    glDeleteProgram(found->second.program);\n", ""),
    ("the device leaves its buffers", DEVICE, "    for (const auto& [id, buffer] : impl_->buffers) glDeleteBuffers(1, &buffer.name);\n", ""),
    ("the device leaves its textures", DEVICE, "    for (const auto& [id, texture] : impl_->textures) glDeleteTextures(1, &texture);\n", ""),
    ("the device leaves its shaders", DEVICE, "    for (const auto& [id, shader] : impl_->shaders) glDeleteProgram(shader.program);\n", ""),
    ("the device leaves its layouts", DEVICE,
     "    for (const VertexArray& vertex_array : impl_->vertex_arrays) glDeleteVertexArrays(1, &vertex_array.name);\n", ""),
    ("forget_state() remembers the indices", DEVICE, "        vertex_array.indices.reset();\n", ""),
    ("forget_state() remembers the rest", DEVICE, "    impl_->bound = {};\n", ""),
    ("the depth test is never switched on", DEVICE, "enable(GL_DEPTH_TEST, state.depth_test);", ""),
    ("a color of four bytes goes from 0 to 255", DEVICE, "GL_UNSIGNED_BYTE, GL_TRUE,", "GL_UNSIGNED_BYTE, GL_FALSE,"),
    ("a static buffer can be written", DEVICE, "if (buffer->usage == BufferUsage::Static) {", "if (false) {"),
    ("each layout is created again", DEVICE, "if (found != vertex_arrays.end()) return;\n", "\n"),
    ("clear() leaves the depths", DEVICE, "    change(impl_->bound.depth_write, true, [] { glDepthMask(GL_TRUE); });\n", ""),
    ("clear() leaves the depths being written", DEVICE, "change(impl_->bound.depth_write, true, [] { glDepthMask(GL_TRUE); });", "glDepthMask(GL_TRUE);"),
    ("the opacity is mixed as the color", DEVICE, "GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA",
     "GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA"),
    ("the picture is read upside down", DEVICE,
     "std::swap_ranges(&image.pixels[top * width], &image.pixels[top * width] + width, &image.pixels[bottom * width]);", ""),
    ("the calls of each frame are added up", DEVICE, "    impl_->draw_calls = 0;\n", ""),
    ("does not notice that there is no memory", DEVICE, "bool has_failed() { return glGetError() != GL_NO_ERROR; }", "bool has_failed() { return false; }"),
    ("a texture can have fewer pixels", DEVICE, "if (image.pixels.size() != usize{width} * height) {", "if (image.pixels.size() > usize{width} * height) {"),
    ("admits a slot for textures that does not exist", DEVICE, "if (slot >= texture_slot_count) {", "if (slot > texture_slot_count) {"),
    ("admits a slot for vertices that does not exist", DEVICE, "if (slot >= vertex_buffer_slot_count) {", "if (slot > vertex_buffer_slot_count) {"),
    ("admits a slot for uniforms that does not exist", DEVICE, "if (slot >= uniform_slot_count) {", "if (slot > uniform_slot_count) {"),
    ("admits a layout of 17 buffers", DEVICE, "if (layout.size() > vertex_buffer_slot_count) {", "if (layout.size() > 2 * vertex_buffer_slot_count) {"),
    ("draws in the window that was used last", DEVICE, "if (glfwGetCurrentContext() != handle) glfwMakeContextCurrent(handle);", "static_cast<void>(handle);"),
    ("the filter is always the same", DEVICE, "filter == Filter::Linear ? GL_LINEAR : GL_NEAREST", "width > 0 || filter == Filter::Linear ? GL_NEAREST : GL_LINEAR"),
    ("a texture is repeated at its sides", DEVICE, "glTextureParameteri(name, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);", "glTextureParameteri(name, GL_TEXTURE_WRAP_S, GL_REPEAT);"),
    ("a texture is repeated above and below", DEVICE, "glTextureParameteri(name, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);", "glTextureParameteri(name, GL_TEXTURE_WRAP_T, GL_REPEAT);"),
    ("only looks at the first texture of an array", COMPILER, "element < size; ++element", "element < (size > 0 ? 1 : 0); ++element"),
    ("the halves of a shader stay", COMPILER, "    glDetachShader(program, vertex.id());\n", ""),
    ("the time is in microseconds", TIMER, "/ 1e6", "/ 1e3"),
    ("the time begins at zero", "opengl/gpu_timer.hpp", "std::optional<f64> milliseconds_;", "std::optional<f64> milliseconds_{0.0};"),
    ("the mistakes are not written in the log", MESSAGES, '        LOG_ERROR("OpenGL: {}", text);\n', "        static_cast<void>(text);\n"),
    # The window
    ("the driver is not asked to explain", WINDOW, "config.debug ? GLFW_TRUE : GLFW_FALSE", "GLFW_FALSE"),
    ("swap_buffers() does not change the current window", WINDOW, "    if (glfwGetCurrentContext() != handle_) glfwMakeContextCurrent(handle_);\n", ""),
    ("a hidden window is seen", WINDOW, "config.visible ? GLFW_TRUE : GLFW_FALSE", "GLFW_TRUE"),
    ("a window ends GLFW", WINDOW, "Window::~Window() { glfwDestroyWindow(handle_); }", "Window::~Window() {\n    glfwDestroyWindow(handle_);\n    glfwTerminate();\n}"),
    ("a window can have no size", WINDOW, "config.width == 0 || config.height == 0 || ", ""),
    # The images
    ("an image has half the memory", IMAGE, "2 * file.size() + 2 * decompressed", "2 * file.size() + decompressed"),
    ("an image can take any memory", IMAGE, "if (size > memory.largest_block) {", "if (size > memory.largest_block && size == 0) {"),
    ("does not look at the sums", IMAGE,
     'if (crc_of(rest.subspan(4, 4 + length)) != read_u32(rest.subspan(8 + length))) return "the file is damaged";\n',
     '        if (crc_of(rest.subspan(4, 4 + length)) != read_u32(rest.subspan(8 + length)) && rest.empty()) return "the file is damaged";\n'),
    ("does not look at the length of a chunk", IMAGE, "if (length > rest.size() - 12) return cut_short;", ""),
    ("does not compare the size with the content", IMAGE, "/ 8 / 1032 > compressed", "/ 8 / 1032 > compressed + (usize{1} << 60)"),
    ("saves an image that is too wide", IMAGE, "width == 0 || height == 0 || width > max_side || height > max_side ||", "width == 0 || height == 0 || height > max_side ||"),
    ("saves an image without all its pixels", IMAGE, "        image.pixels.size() != usize{width} * height) {", "        image.pixels.size() > usize{width} * height) {"),
    # The rest of the engine
    ("the device deletes in the window that was used last", DEVICE, "    // Also for the timer, which goes away with impl_.\n    impl_->make_current();\n", ""),
    ("the mistakes of others are taken for a lack of memory", DEVICE, "    while (glGetError() != GL_NO_ERROR) {\n    }\n", ""),
    ("the drawings with indices are not counted", DEVICE, "command.vertex_offset, command.first_instance);\n    ++impl_->draw_calls;\n", "command.vertex_offset, command.first_instance);\n"),
    ("the first index is counted in bytes", DEVICE, "usize{command.first_index} * sizeof(u32)", "usize{command.first_index}"),
    ("the offset of the vertices is ignored with indices", DEVICE, "command.vertex_offset, command.first_instance", "0, command.first_instance"),
    ("the first instance is ignored with indices", DEVICE, "command.vertex_offset, command.first_instance", "command.vertex_offset, 0"),
    ("only one instance with indices", DEVICE, "static_cast<GLsizei>(command.instance_count), command.vertex_offset", "1, command.vertex_offset"),
    ("the first instance is ignored", DEVICE, "static_cast<GLsizei>(command.instance_count), command.first_instance);", "static_cast<GLsizei>(command.instance_count), 0);"),
    ("only one instance", DEVICE, "static_cast<GLsizei>(command.instance_count), command.first_instance);", "1, command.first_instance);"),
    ("the first vertex is ignored", DEVICE, "static_cast<GLint>(command.first_vertex)", "0"),
    ("what advances with each instance advances with each vertex", DEVICE, "layout[slot].per_instance ? 1 : 0", "0"),
    ("the offset of the vertices in their buffer is ignored", DEVICE, "static_cast<GLintptr>(vertices.offset)", "0"),
    ("always writes at the beginning of the buffer", DEVICE, "glNamedBufferSubData(buffer->name, static_cast<GLintptr>(offset),", "glNamedBufferSubData(buffer->name, 0,"),
    ("an offset after the end of the buffer starts again from zero", DEVICE, "offset > buffer->size || ", ""),
    ("a buffer can have no bytes", DEVICE, 'if (desc.size == 0) return', 'if (desc.size == 0 && !content.empty()) return'),
    ("a static buffer can have no content", DEVICE, "desc.usage == BufferUsage::Static && content.empty()", "desc.usage == BufferUsage::Static && content.size() == 1"),
    ("a buffer can have less content than its size", DEVICE, "content.size() != desc.size", "content.size() > desc.size"),
    ("a texture can be too large", DEVICE, "width > largest || ", ""),
    ("a texture can have no size", DEVICE, "width == 0 || ", ""),
    ("the layout before is used in place of a wrong one", DEVICE, "        impl_->requested.vertex_array.reset();\n", ""),
    ("the lines are triangles", DEVICE, "return GL_LINES;", "return GL_TRIANGLES;"),
    ("the strips of lines are lines", DEVICE, "return GL_LINE_STRIP;", "return GL_LINES;"),
    ("the points are lines", DEVICE, "return GL_POINTS;", "return GL_LINES;"),
    ("the strips of triangles are triangles", DEVICE, "return GL_TRIANGLE_STRIP;", "return GL_TRIANGLES;"),
    ("the size of the part of a uniform buffer is ignored", DEVICE, "uniform.size == 0 ? after_offset : uniform.size", "after_offset"),
    ("the colors are always mixed", DEVICE, "enable(GL_BLEND, state.blend);", "enable(GL_BLEND, true);"),
    ("the depths are always written", DEVICE, "glDepthMask(state.depth_write ? GL_TRUE : GL_FALSE)", "glDepthMask(GL_TRUE)"),
    ("the depth test is never switched off", DEVICE, "enable(GL_DEPTH_TEST, state.depth_test);", "enable(GL_DEPTH_TEST, true);"),
    ("one number is two", DEVICE, "return numbers(1);", "return numbers(2);"),
    ("two numbers are one", DEVICE, "return numbers(2);", "return numbers(1);"),
    ("three numbers are two", DEVICE, "return numbers(3);", "return numbers(2);"),
    ("four numbers are three", DEVICE, "return numbers(4);", "return numbers(3);"),
    ("any texture exists", DEVICE, "return impl_->textures.contains(texture.id);", "return texture.id != 0;"),
    ("nothing is drawn without vertices", DEVICE, "if (!requested.vertex_array) {", "if (!requested.vertex_array || vertex_arrays[*requested.vertex_array].layout.empty()) {"),
    ("the halves of a wrong shader stay", COMPILER, "    ~Stage() { glDeleteShader(shader_); }\n", "    ~Stage() = default;\n"),
    ("a shader whose halves do not fit stays", COMPILER, "        glDeleteProgram(program);\n", ""),
    ("the error does not have what the compiler says of the vertices", COMPILER, "name, vertex.errors()", 'name, ""'),
    ("the error does not have what the compiler says of the pixels", COMPILER, "name, fragment.errors()", 'name, ""'),
    ("the error does not have what the linker says", COMPILER, "    text.resize(static_cast<usize>(length));\n    return text;\n}\n\n// How many textures", "    text.clear();\n    return text;\n}\n\n// How many textures"),
    ("the error of the linker does not say which shader it is", COMPILER, "do not fit:\\n{}\", name, link_errors(program)", "do not fit:\\n{}\", \"\", link_errors(program)"),
    ("each texture of an array is in the slot of the first", COMPILER, "location + element", "location"),
    ("a frame that did not end is measured again", TIMER, "is_measuring_ || ", ""),
    ("the queries of the time stay", TIMER, "GpuTimer::~GpuTimer() { glDeleteQueries(static_cast<GLsizei>(queries_.size()), queries_.data()); }", "GpuTimer::~GpuTimer() = default;"),
    ("what the driver tells of itself is written", MESSAGES, "    glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION, 0, nullptr, GL_FALSE);\n", ""),
    # The rest of the window
    ("the window has what the program asked GLFW for", WINDOW, "    glfwDefaultWindowHints();\n", ""),
    ("what is drawn does not reach the window", WINDOW, "    glfwSwapBuffers(handle_);\n", ""),
    ("the window does not attend to the system", WINDOW, "{ glfwPollEvents(); }", "{}"),
    ("an older OpenGL is enough", WINDOW, "glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);", "glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);"),
    ("the window always says that it is open", WINDOW, "return glfwWindowShouldClose(handle_) == GLFW_TRUE;", "return handle_ == nullptr;"),
    # The rest of the images
    ("admits a kind of color that does not exist", IMAGE, "if (color_type >= channels.size()) return", "if (color_type >= 1000) return"),
    ("admits an image that is larger than a texture", IMAGE, "if (width > max_side || height > max_side) return", "if (width > 2 * max_side || height > 2 * max_side) return"),
    ("does not look at the signature", IMAGE, "file.size() < signature.size() || text_of(file.first(signature.size())) != signature", "file.size() < signature.size()"),
    ("does not look at the length of the header", IMAGE, 'type != "IHDR" || length != 13', 'type != "IHDR"'),
    ("does not look at the name of the header", IMAGE, 'type != "IHDR" || length != 13', "length != 13"),
    ("a file of any size is read", IMAGE, "!failure && size > max_file_size", "!failure && size > max_file_size && size % 2 == 1"),
    # The rest of the 2D renderer
    ("the renderer leaves its buffer", RENDERER, "    impl_->device->destroy_buffer(impl_->buffer);\n", ""),
    ("the renderer leaves its texture", RENDERER, "    impl_->device->destroy_texture(impl_->white);\n", ""),
    ("the renderer leaves its shader", RENDERER, "    impl_->device->destroy_shader(impl_->shader);\n", ""),
    ("the smaller buffer stays", RENDERER, "        device->destroy_buffer(buffer);\n", ""),
    ("the pivot is upside down", RENDERER, "0.5f - sprite.pivot.y", "sprite.pivot.y - 0.5f"),
    ("the pivot is on the other side", RENDERER, "0.5f - sprite.pivot.x", "sprite.pivot.x - 0.5f"),
    ("does not flip from side to side", RENDERER, "if (sprite.flip_horizontal) std::swap(upper_left.x, lower_right.x);", ""),
    ("the width does not have the scale of the transform", RENDERER, "x * sprite.size.x * transform.scale.x", "x * sprite.size.x"),
    ("the height does not have the scale of the transform", RENDERER, "y * sprite.size.y * transform.scale.y", "y * sprite.size.y"),
    ("the sprites do not have their color", RENDERER, ".color = sprite.color_modulation", ".color = Color::white()"),
    ("the circles do not have their depth", RENDERER, ".kind = Kind::Circle},\n               {}, z_order);", ".kind = Kind::Circle},\n               {}, 0.0f * z_order);"),
    ("the lines do not have their depth", RENDERER, ".color = color,\n                .kind = Kind::Plain},\n               {}, z_order);", ".color = color,\n                .kind = Kind::Plain},\n               {}, 0.0f * z_order);"),
    ("the rectangles do not have their depth", RENDERER, ".color_modulation = color, .z_order = z_order}", ".color_modulation = color, .z_order = 0.0f * z_order}"),
    ("the rectangles do not turn", RENDERER, "draw_sprite(Transform{center, rotation},", "draw_sprite(Transform{center, 0.0f * rotation},"),
    ("does not say that a camera was not ended", RENDERER, "    if (impl_->has_camera) {\n        LOG_ERROR(\"{} shapes", "    if (impl_->has_camera && impl_->submitted == 1000) {\n        LOG_ERROR(\"{} shapes"),
    ("counts what was asked of the camera before", RENDERER, "    impl_->submitted = 0;\n", ""),
    ("the camera turns the other way on the way there", CAMERA, "detail::Rotation(rotation).undo(place - position)", "detail::Rotation(rotation).apply(place - position)"),
    ("the circles have steps in their edge", SHADER, "clamp((1.0 - distance_to_center) / fwidth(distance_to_center) + 0.5, 0.0, 1.0)", "step(distance_to_center, 1.0)"),
]


def run(*command: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(command, capture_output=True, text=True, errors="replace", check=False)


def build() -> subprocess.CompletedProcess[str]:
    return run("cmake", "--build", "--preset", "debug", "--target", "ecscope_graphics_tests", "ecscope_graphics_data_tests",
               "ecscope_window_probe", "ecscope_crossing_ball")


def failed_tests() -> list[str]:
    result = run("ctest", "--preset", "debug", "-R", "graphics")
    found = re.findall(r"^\t *\d+ - (?:graphics|graphics_data)\.(\S+) \(", result.stdout, re.MULTILINE)
    if result.returncode != 0 and not found:
        found = [f"ctest ends with {result.returncode}: {result.stdout[-1000:]}"]
    return sorted(found)


def main() -> int:
    shard, shards = int(sys.argv[1]), int(sys.argv[2])
    for name, file, old, _ in CHANGES:
        assert (SOURCES / file).read_text().count(old) == 1, name
    assert build().returncode == 0
    assert failed_tests() == []
    survivors = 0
    chosen = [change for number, change in enumerate(CHANGES) if number % shards == shard]
    for name, file, old, new in chosen:
        path = SOURCES / file
        original = path.read_text()
        path.write_text(original.replace(old, new))
        built = build()
        if built.returncode != 0:
            survivors += 1
            print(f"DOES NOT COMPILE  {name}\n{built.stdout[-2000:]}", flush=True)
        else:
            failed = failed_tests()
            survivors += not failed
            print(f"{'caught' if failed else 'SURVIVES'}  {name}: {', '.join(failed)}", flush=True)
        path.write_text(original)
    print(f"{len(chosen) - survivors} of {len(chosen)} caught")
    return 1 if survivors else 0


if __name__ == "__main__":
    sys.exit(main())
