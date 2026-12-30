#include <ecscope/graphics/image.hpp>

#include <array>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace {

// A file of a few kilobytes can become gigabytes when it is decompressed, and
// stb_image does not compare the result with the size of the image until it has
// all of it. So it only gets the memory that an image of that size needs.
struct Memory {
    std::size_t largest_block{0};
    bool refused{false};
};
thread_local Memory memory;

void* reserve(void* block, std::size_t size) {
    if (size > memory.largest_block) {
        memory.refused = true;
        return nullptr;
    }
    return std::realloc(block, size);
}

}  // namespace

// Its functions stay in this file, so that a program can have its own copy.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_FAILURE_USERMSG
#define STBI_MALLOC(size) reserve(nullptr, size)
#define STBI_REALLOC(block, size) reserve(block, size)
#define STBI_FREE(block) std::free(block)
#include <stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

namespace ecscope::graphics {

namespace {

// The largest textures that OpenGL 4.5 guarantees.
constexpr u32 max_side = 16384;

// stb_image counts the bytes of a file with an int.
constexpr usize max_file_size = INT_MAX;
constexpr std::string_view too_long = "the file has more than 2 GB";

using Bytes = std::span<const std::byte>;

std::string_view text_of(Bytes bytes) { return {reinterpret_cast<const char*>(bytes.data()), bytes.size()}; }

u32 read_u32(Bytes bytes) {
    u32 value = 0;
    for (const std::byte byte : bytes.first(4)) value = value << 8 | std::to_integer<u32>(byte);
    return value;
}

// The CRC-32 of the PNG standard, one byte at a time.
constexpr auto crc_table = [] {
    std::array<u32, 256> table{};
    for (u32 i = 0; i < table.size(); ++i) {
        u32 crc = i;
        for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ ((crc & 1) != 0 ? 0xEDB88320u : 0u);
        table[i] = crc;
    }
    return table;
}();

u32 crc_of(Bytes bytes) {
    u32 crc = 0xFFFFFFFFu;
    for (const std::byte byte : bytes) crc = crc >> 8 ^ crc_table[(crc ^ std::to_integer<u32>(byte)) & 0xFF];
    return ~crc;
}

Size size_in(Bytes header) { return {.width = read_u32(header), .height = read_u32(header.subspan(4))}; }

// What is wrong in the header, if the compressed pixels take this number of bytes.
std::optional<std::string_view> problem_of_header(Bytes header, usize compressed) {
    const auto [width, height] = size_in(header);
    if (width > max_side || height > max_side) return "it is too large";

    const auto bits = std::to_integer<usize>(header[8]);
    const auto color_type = std::to_integer<usize>(header[9]);
    constexpr std::array<usize, 7> channels{1, 0, 3, 1, 2, 0, 4};
    if (color_type >= channels.size()) return "its kind of color does not exist";
    // The compression of a PNG makes nothing more than 1032 times smaller.
    if (usize{width} * height * bits * channels[color_type] / 8 / 1032 > compressed) {
        return "it says that it is larger than its content";
    }
    return std::nullopt;
}

// stb_image does not look at the sums of a PNG, so it reads a damaged one as if
// nothing had happened. It also reserves the memory for the size that the
// header says before it knows whether the pixels are there. This says what is
// wrong with the file before stb_image reads it.
std::optional<std::string_view> problem_of(Bytes file) {
    constexpr std::string_view signature = "\x89PNG\r\n\x1a\n";
    constexpr std::string_view cut_short = "the file is cut short";
    if (file.size() < signature.size() || text_of(file.first(signature.size())) != signature) return "it is not a PNG";

    Bytes rest = file.subspan(signature.size());
    Bytes header;
    usize compressed = 0;
    while (true) {
        // A chunk has a length, a type of four letters, its content and a sum.
        if (rest.size() < 12) return cut_short;
        const usize length = read_u32(rest);
        if (length > rest.size() - 12) return cut_short;
        const std::string_view type = text_of(rest.subspan(4, 4));
        const Bytes content = rest.subspan(8, length);
        if (crc_of(rest.subspan(4, 4 + length)) != read_u32(rest.subspan(8 + length))) return "the file is damaged";
        rest = rest.subspan(12 + length);

        if (header.empty()) {
            if (type != "IHDR" || length != 13) return "it does not start with its size";
            header = content;
        }
        if (type == "IDAT") compressed += length;
        if (type == "IEND") return problem_of_header(header, compressed);
    }
}

template <typename T>
GraphicsResult<T> error(ErrorKind kind, std::string message) {
    return GraphicsResult<T>::Err({kind, std::move(message)});
}

}  // namespace

GraphicsResult<Image> decode_png(std::span<const std::byte> file) {
    const auto invalid = [](std::string_view why) {
        return error<Image>(ErrorKind::InvalidImage, std::format("The image cannot be read: {}", why));
    };
    if (file.size() > max_file_size) return invalid(too_long);
    if (const auto problem = problem_of(file)) return invalid(*problem);

    // The header is always in the same place. A pixel takes up to 8 bytes and a
    // row two more, an interlaced image has up to twice its rows and two more,
    // and stb_image reserves twice what it had when it needs more.
    const Size size = size_in(file.subspan(16));
    const usize pixel_count = usize{size.width} * size.height;
    const usize decompressed = 8 * pixel_count + 2 * (2 * usize{size.height} + 2);
    memory = {.largest_block = 4096 + 2 * file.size() + 2 * decompressed};

    int width = 0;
    int height = 0;
    int channels = 0;
    const std::unique_ptr<stbi_uc, void (*)(void*)> pixels(
        stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(file.data()), static_cast<int>(file.size()), &width,
                              &height, &channels, 4),
        stbi_image_free);
    if (memory.refused) return invalid("its content takes more memory than an image of its size");
    if (!pixels) return invalid(stbi_failure_reason());

    Image image{.size = size, .pixels = std::vector<Color>(pixel_count)};
    std::memcpy(image.pixels.data(), pixels.get(), pixel_count * sizeof(Color));
    return GraphicsResult<Image>::Ok(std::move(image));
}

GraphicsResult<Image> load_png(const std::filesystem::path& path) {
    const auto invalid = [&](std::string_view why) {
        return error<Image>(ErrorKind::InvalidImage, std::format("{}: {}", path.string(), why));
    };
    std::error_code failure;
    const std::uintmax_t size = std::filesystem::file_size(path, failure);
    if (!failure && size > max_file_size) return invalid(too_long);

    std::vector<std::byte> content(failure ? 0 : size);
    std::ifstream stream(path, std::ios::binary);
    if (failure || !stream.read(reinterpret_cast<char*>(content.data()), static_cast<std::streamsize>(size))) {
        return error<Image>(ErrorKind::FileAccess, std::format("The file {} cannot be read", path.string()));
    }
    auto image = decode_png(content);
    return image.is_ok() ? std::move(image) : invalid(image.unwrap_err().message);
}

GraphicsResult<void> save_png(const Image& image, const std::filesystem::path& path) {
    const auto [width, height] = image.size;
    if (width == 0 || height == 0 || width > max_side || height > max_side ||
        image.pixels.size() != usize{width} * height) {
        return error<void>(
            ErrorKind::InvalidArgument,
            std::format("An image of {} by {} with {} pixels cannot be saved: each side goes from 1 to {} "
                        "and there is a pixel for each place",
                        width, height, image.pixels.size(), max_side));
    }
    std::ofstream stream(path, std::ios::binary);
    const auto write = [](void* context, void* data, int size) {
        static_cast<std::ofstream*>(context)->write(static_cast<const char*>(data), size);
    };
    const int written = stbi_write_png_to_func(write, &stream, static_cast<int>(width), static_cast<int>(height), 4,
                                               image.pixels.data(), static_cast<int>(width * sizeof(Color)));
    stream.close();
    if (written == 0 || !stream) {
        return error<void>(ErrorKind::FileAccess, std::format("The file {} cannot be written", path.string()));
    }
    return GraphicsResult<void>::Ok();
}

}  // namespace ecscope::graphics
