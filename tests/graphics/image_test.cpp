#include <ecscope/graphics/image.hpp>

#include <gtest/gtest.h>

#include "png_writer.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace ecscope::graphics;
using namespace ecscope::tests;

// An image where no pixel is like another.
Image different_pixels(Size size) {
    Image image{.size = size, .pixels = {}};
    for (u32 y = 0; y < size.height; ++y) {
        for (u32 x = 0; x < size.width; ++x) {
            image.pixels.push_back(
                {static_cast<u8>(x * 60), static_cast<u8>(y * 60), static_cast<u8>(x * y), static_cast<u8>(255 - x)});
        }
    }
    return image;
}

Bytes rows_of(const Image& image) {
    Bytes rows;
    for (u32 y = 0; y < image.size.height; ++y) {
        rows.push_back(std::byte{0});
        append(rows, std::as_bytes(std::span(image.pixels).subspan(usize{y} * image.size.width, image.size.width)));
    }
    return rows;
}

Bytes png_of(const Image& image) {
    return png_file({.width = image.size.width, .height = image.size.height}, rows_of(image));
}

std::string error_of(const GraphicsResult<Image>& result) {
    return result.is_err() ? result.unwrap_err().message : "there was no error";
}

// A folder that is gone when the test ends.
class ImageFileTest : public ::testing::Test {
protected:
    ImageFileTest() {
        std::random_device random;
        folder_ = std::filesystem::temp_directory_path() / ("ecscope_image_test_" + std::to_string(random()));
        std::filesystem::create_directory(folder_);
    }
    ~ImageFileTest() override { std::filesystem::remove_all(folder_); }

    const std::filesystem::path& folder() const { return folder_; }

private:
    std::filesystem::path folder_;
};

TEST(ImageTest, EachPixelIsReadInItsPlace) {
    const Image original = different_pixels({4, 3});
    const auto read = decode_png(png_of(original));
    ASSERT_TRUE(read.is_ok()) << error_of(read);
    EXPECT_EQ(read.unwrap().size, (Size{4, 3}));
    EXPECT_EQ(read.unwrap().pixels, original.pixels);
    EXPECT_EQ(read.unwrap().at(3, 2), (Color{180, 120, 6, 252}));
}

TEST(ImageTest, TheOtherKindsOfPngAreReadWithTheSameChannels) {
    const auto gray =
        decode_png(png_file({.width = 2, .height = 1, .color_type = ColorType::Gray}, bytes_of({0, 0x10, 0xF0})));
    ASSERT_TRUE(gray.is_ok()) << error_of(gray);
    EXPECT_EQ(gray.unwrap().pixels, (std::vector<Color>{{0x10, 0x10, 0x10}, {0xF0, 0xF0, 0xF0}}));

    const auto deep =
        decode_png(png_file({.width = 1, .height = 1, .bits_per_channel = 16, .color_type = ColorType::Rgb},
                            bytes_of({0, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC})));
    ASSERT_TRUE(deep.is_ok()) << error_of(deep);
    EXPECT_EQ(deep.unwrap().pixels, (std::vector<Color>{{0x12, 0x56, 0x9A}}));

    // Two colors, and one bit for each pixel: the second, the first, the second.
    const auto palette =
        decode_png(png_file({.width = 3, .height = 1, .bits_per_channel = 1, .color_type = ColorType::Palette},
                            bytes_of({0, 0b10100000}), bytes_of({1, 2, 3, 4, 5, 6})));
    ASSERT_TRUE(palette.is_ok()) << error_of(palette);
    EXPECT_EQ(palette.unwrap().pixels, (std::vector<Color>{{4, 5, 6}, {1, 2, 3}, {4, 5, 6}}));
}

TEST(ImageTest, AnInterlacedPngIsReadInOrder) {
    // First the pixel of the corner, then the one on its right and then the row
    // below, each part with its own rows.
    const auto read = decode_png(png_file({.width = 2, .height = 2, .color_type = ColorType::Gray, .interlaced = true},
                                          bytes_of({0, 10, 0, 20, 0, 30, 40})));
    ASSERT_TRUE(read.is_ok()) << error_of(read);
    EXPECT_EQ(read.unwrap().pixels, (std::vector<Color>{{10, 10, 10}, {20, 20, 20}, {30, 30, 30}, {40, 40, 40}}));
}

// The kind that takes the most memory to read: 8 bytes for each pixel, and
// seven parts with their own rows, which have a byte more each.
TEST(ImageTest, ALargeInterlacedPngHasEnoughMemory) {
    constexpr usize side = 200;
    Bytes file;
    append(file, png_signature);
    append(file, header_chunk({.width = side, .height = side, .bits_per_channel = 16, .interlaced = true}));
    // The seven parts have fewer than twice the rows of the image.
    append(file, chunk("IDAT", zlib_of_zeros(8 * side * side + 2 * side)));
    append(file, chunk("IEND", {}));
    const auto read = decode_png(file);
    ASSERT_TRUE(read.is_ok()) << error_of(read);
    EXPECT_EQ(read.unwrap().pixels, std::vector<Color>(side * side, Color{0, 0, 0, 0}));
}

TEST(ImageTest, AFileThatIsCutShortIsAnErrorWhereverItIsCut) {
    const Bytes file = png_of(different_pixels({4, 4}));
    ASSERT_TRUE(decode_png(file).is_ok());
    for (usize size = 0; size < file.size(); ++size) {
        // With its exact size, so that AddressSanitizer notices any byte that
        // is read after the end.
        const Bytes part(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(size));
        const auto read = decode_png(part);
        ASSERT_TRUE(read.is_err()) << "with " << size << " of its " << file.size() << " bytes";
        EXPECT_EQ(read.unwrap_err().kind, ErrorKind::InvalidImage);
    }
}

TEST(ImageTest, ADamagedByteIsAnErrorWhereverItIs) {
    Bytes file = png_of(different_pixels({4, 4}));
    for (usize i = 0; i < file.size(); ++i) {
        file[i] ^= std::byte{0x10};
        EXPECT_TRUE(decode_png(file).is_err()) << "with a change in the byte " << i;
        file[i] ^= std::byte{0x10};
    }
}

TEST(ImageTest, ASizeThatTheContentDoesNotHaveIsAnError) {
    const Bytes rows = rows_of(different_pixels({4, 4}));
    for (const Size size : {Size{0, 4}, Size{4, 0}, Size{5, 4}, Size{4, 5}, Size{4000, 4000}, Size{0x7FFFFFFF, 1},
                            Size{1, 0x7FFFFFFF}, Size{0xFFFFFFFF, 0xFFFFFFFF}, Size{0x01000000, 0x01000000}}) {
        const auto read = decode_png(png_file({.width = size.width, .height = size.height}, rows));
        ASSERT_TRUE(read.is_err()) << size.width << " by " << size.height;
        EXPECT_EQ(read.unwrap_err().kind, ErrorKind::InvalidImage);
    }
}

TEST(ImageTest, ItIsNotLargerThanATexture) {
    const auto longest = decode_png(png_of({.size = {16384, 1}, .pixels = std::vector<Color>(16384)}));
    EXPECT_TRUE(longest.is_ok()) << error_of(longest);
    for (const Size size : {Size{16385, 1}, Size{1, 16385}}) {
        const auto read = decode_png(png_of({.size = size, .pixels = std::vector<Color>(16385)}));
        ASSERT_TRUE(read.is_err()) << size.width << " by " << size.height;
        EXPECT_NE(read.unwrap_err().message.find("too large"), std::string::npos) << read.unwrap_err().message;
    }
}

TEST(ImageTest, NoMemoryIsReservedForASizeThatIsNotPossible) {
    // In 78 bytes there cannot be the 1 GB of pixels that this one declares.
    const auto read = decode_png(png_file({.width = 16384, .height = 16384}, bytes_of({0, 1, 2, 3, 4})));
    ASSERT_TRUE(read.is_err());
    EXPECT_NE(read.unwrap_err().message.find("larger than its content"), std::string::npos)
        << read.unwrap_err().message;
}

TEST(ImageTest, ASmallFileDoesNotTakeTheMemoryOfALargeOne) {
    // One pixel, and a content of 0.4 MB that becomes 64 MB.
    Bytes file;
    append(file, png_signature);
    append(file, header_chunk({.width = 1, .height = 1}));
    append(file, chunk("IDAT", zlib_of_zeros(usize{64} << 20)));
    append(file, chunk("IEND", {}));
    ASSERT_LT(file.size(), 500'000u);
    const auto read = decode_png(file);
    ASSERT_TRUE(read.is_err());
    EXPECT_NE(read.unwrap_err().message.find("more memory"), std::string::npos) << read.unwrap_err().message;
}

TEST(ImageTest, AFileThatIsNotAPngIsAnError) {
    Bytes text;
    append(text, "This is not an image, and it is longer than the header of a PNG.");
    const auto read = decode_png(text);
    ASSERT_TRUE(read.is_err());
    EXPECT_NE(read.unwrap_err().message.find("not a PNG"), std::string::npos) << read.unwrap_err().message;
}

TEST(ImageTest, AWrongHeaderIsAnError) {
    const auto error_with = [](const Bytes& header) {
        Bytes file;
        append(file, png_signature);
        append(file, header);
        append(file, chunk("IEND", {}));
        return error_of(decode_png(file));
    };
    // One that is not there, two that are cut short and one with another name.
    for (const Bytes& header : {Bytes{}, chunk("IHDR", {}), chunk("IHDR", Bytes(12)), chunk("tEXt", Bytes(13))}) {
        EXPECT_NE(error_with(header).find("does not start with its size"), std::string::npos) << error_with(header);
    }
    // One by one, with 8 bits of a kind of color that does not exist.
    const Bytes header = chunk("IHDR", bytes_of({0, 0, 0, 1, 0, 0, 0, 1, 8, 200, 0, 0, 0}));
    EXPECT_NE(error_with(header).find("kind of color"), std::string::npos) << error_with(header);
}

// The sums are right, so these reach the part that decompresses.
TEST(ImageTest, WrongContentIsNeverReadOutOfBounds) {
    const Bytes right = zlib_without_compression(rows_of(different_pixels({4, 4})));
    for (u32 seed = 0; seed < 3000; ++seed) {
        std::mt19937 random(seed);
        Bytes content = right;
        for (int changes = std::uniform_int_distribution(1, 4)(random); changes > 0; --changes) {
            const usize place = std::uniform_int_distribution<usize>(0, content.size() - 1)(random);
            content[place] = static_cast<std::byte>(std::uniform_int_distribution(0, 255)(random));
        }
        content.resize(std::uniform_int_distribution<usize>(1, content.size())(random));
        Bytes file;
        append(file, png_signature);
        append(file, header_chunk({.width = 4, .height = 4}));
        append(file, chunk("IDAT", content));
        append(file, chunk("IEND", {}));
        const auto read = decode_png(file);
        if (read.is_ok()) {
            EXPECT_EQ(read.unwrap().pixels.size(), 16u) << "with the seed " << seed;
        }
    }
}

TEST_F(ImageFileTest, AnImageThatIsSavedIsReadAgain) {
    const Image original = different_pixels({4, 3});
    const auto saved = save_png(original, folder() / "image.png");
    ASSERT_TRUE(saved.is_ok()) << saved.unwrap_err().message;
    const auto read = load_png(folder() / "image.png");
    ASSERT_TRUE(read.is_ok()) << error_of(read);
    EXPECT_EQ(read.unwrap().size, original.size);
    EXPECT_EQ(read.unwrap().pixels, original.pixels);
}

TEST_F(ImageFileTest, TheErrorSaysWhichFileItIs) {
    for (const auto& path : {folder() / "missing.png", folder()}) {
        const auto read = load_png(path);
        ASSERT_TRUE(read.is_err());
        EXPECT_EQ(read.unwrap_err().kind, ErrorKind::FileAccess);
        EXPECT_NE(read.unwrap_err().message.find(path.string()), std::string::npos) << read.unwrap_err().message;
    }

    std::ofstream(folder() / "text.png") << "text";
    const auto text = load_png(folder() / "text.png");
    ASSERT_TRUE(text.is_err());
    EXPECT_EQ(text.unwrap_err().kind, ErrorKind::InvalidImage);
    EXPECT_NE(text.unwrap_err().message.find("text.png"), std::string::npos) << text.unwrap_err().message;

    const auto saved = save_png(different_pixels({4, 3}), folder() / "missing" / "image.png");
    ASSERT_TRUE(saved.is_err());
    EXPECT_EQ(saved.unwrap_err().kind, ErrorKind::FileAccess);
}

TEST_F(ImageFileTest, AFileThatDoesNotFitInMemoryIsNotRead) {
    // It takes no space on the disk: nothing has been written in it.
    std::ofstream(folder() / "huge.png").close();
    std::filesystem::resize_file(folder() / "huge.png", std::uintmax_t{1} << 40);
    const auto read = load_png(folder() / "huge.png");
    ASSERT_TRUE(read.is_err());
    EXPECT_EQ(read.unwrap_err().kind, ErrorKind::InvalidImage);
    EXPECT_NE(read.unwrap_err().message.find("huge.png"), std::string::npos) << read.unwrap_err().message;
}

TEST_F(ImageFileTest, AnImageThatIsNotPossibleIsNotSaved) {
    EXPECT_TRUE(save_png({.size = {4, 3}, .pixels = std::vector<Color>(11)}, folder() / "image.png").is_err());
    EXPECT_TRUE(save_png({.size = {0, 0}, .pixels = {}}, folder() / "image.png").is_err());
    // load_png() would not read this one.
    EXPECT_TRUE(save_png({.size = {16385, 1}, .pixels = std::vector<Color>(16385)}, folder() / "image.png").is_err());
    EXPECT_FALSE(std::filesystem::exists(folder() / "image.png"));
}

}  // namespace
