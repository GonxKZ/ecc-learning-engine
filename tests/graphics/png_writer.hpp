#pragma once

// Writes PNG files byte by byte, to also be able to write wrong ones.

#include <ecscope/core/types.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <initializer_list>
#include <span>
#include <string_view>
#include <vector>

namespace ecscope::tests {

using Bytes = std::vector<std::byte>;

inline void append(Bytes& bytes, std::span<const std::byte> more) {
    bytes.insert(bytes.end(), more.begin(), more.end());
}
inline void append(Bytes& bytes, std::string_view text) { append(bytes, std::as_bytes(std::span(text))); }
inline void append_big_endian(Bytes& bytes, u32 value) {
    for (const int shift : {24, 16, 8, 0}) bytes.push_back(static_cast<std::byte>(value >> shift));
}

// The definition of the CRC-32 of the PNG standard, bit by bit.
inline u32 crc32(std::span<const std::byte> bytes) {
    u32 crc = 0xFFFFFFFFu;
    for (const std::byte byte : bytes) {
        crc ^= std::to_integer<u32>(byte);
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1u) != 0 ? 0xEDB88320u : 0u);
    }
    return ~crc;
}

inline Bytes chunk(std::string_view type, std::span<const std::byte> content) {
    Bytes bytes;
    append_big_endian(bytes, static_cast<u32>(content.size()));
    append(bytes, type);
    append(bytes, content);
    append_big_endian(bytes, crc32(std::span(bytes).subspan(4)));
    return bytes;
}

// A zlib stream that keeps the content as it is, in blocks of up to 65535 bytes.
inline Bytes zlib_without_compression(std::span<const std::byte> content) {
    Bytes bytes{std::byte{0x78}, std::byte{0x01}};
    u32 low = 1;
    u32 high = 0;
    for (const std::byte byte : content) {
        low = (low + std::to_integer<u32>(byte)) % 65521;
        high = (high + low) % 65521;
    }
    do {
        const usize size = std::min<usize>(content.size(), 65535);
        const std::byte is_last{size == content.size() ? u8{1} : u8{0}};
        const auto low_byte = static_cast<std::byte>(size & 0xFF);
        const auto high_byte = static_cast<std::byte>(size >> 8);
        append(bytes, std::array{is_last, low_byte, high_byte, ~low_byte, ~high_byte});
        append(bytes, content.first(size));
        content = content.subspan(size);
    } while (!content.empty());
    append_big_endian(bytes, high << 16 | low);
    return bytes;
}

// A zlib stream that becomes these zeros, or some more, and takes 158 times
// less: one zero, and "repeat the last byte 258 times" over and over.
inline Bytes zlib_of_zeros(usize count) {
    Bytes bytes{std::byte{0x78}, std::byte{0x01}};
    u32 bits = 0;
    int bit_count = 0;
    const auto add = [&](u32 value, int width) {
        for (int i = 0; i < width; ++i) {
            bits |= (value >> i & 1u) << bit_count;
            if (++bit_count == 8) {
                bytes.push_back(static_cast<std::byte>(bits));
                bits = 0;
                bit_count = 0;
            }
        }
    };
    add(0b011, 3);       // the only block, with the fixed codes
    add(0b00001100, 8);  // a zero
    const usize repetitions = (count + 257) / 258;
    for (usize i = 0; i < repetitions; ++i) add(0b10100011, 13);  // 258 bytes from one place back
    add(0, 7);                                                    // the end of the block
    if (bit_count > 0) bytes.push_back(static_cast<std::byte>(bits));
    append_big_endian(bytes, static_cast<u32>((repetitions * 258 + 1) % 65521) << 16 | 1);
    return bytes;
}

enum class ColorType : u8 { Gray = 0, Rgb = 2, Palette = 3, Rgba = 6 };

struct PngHeader {
    u32 width;
    u32 height;
    u8 bits_per_channel{8};
    ColorType color_type{ColorType::Rgba};
    bool interlaced{false};
};

inline constexpr std::string_view png_signature = "\x89PNG\r\n\x1a\n";

inline Bytes header_chunk(const PngHeader& header) {
    Bytes content;
    append_big_endian(content, header.width);
    append_big_endian(content, header.height);
    append(content, std::array{std::byte{header.bits_per_channel}, static_cast<std::byte>(header.color_type),
                               std::byte{0}, std::byte{0}, static_cast<std::byte>(header.interlaced)});
    return chunk("IHDR", content);
}

// The rows go one after the other, each one preceded by a 0: no filter.
inline Bytes png_file(const PngHeader& header, std::span<const std::byte> rows,
                      std::span<const std::byte> palette = {}) {
    Bytes file;
    append(file, png_signature);
    append(file, header_chunk(header));
    if (!palette.empty()) append(file, chunk("PLTE", palette));
    append(file, chunk("IDAT", zlib_without_compression(rows)));
    append(file, chunk("IEND", {}));
    return file;
}

inline Bytes bytes_of(std::initializer_list<int> values) {
    Bytes bytes;
    for (const int value : values) bytes.push_back(static_cast<std::byte>(value));
    return bytes;
}

}  // namespace ecscope::tests
