#include "TestCommunicationService.h"
#include "LZ4.h"
#include <array>
#include <algorithm>

TEST(LZ4Tests, RoundTripBlockSizes)
{
    for(size_t size : {size_t(1), size_t(52), size_t(432), size_t(4096)}) {
        std::vector<uint8_t> input(size), decoded(size);
        for(size_t i = 0; i < size; ++i) input[i] = static_cast<uint8_t>(i * 17);
        std::array<uint8_t, 4200> encoded{};
        size_t encodedSize = encoded.size();
        ASSERT_TRUE(Kernel::EncodeLZ4Block(input.data(), size, encoded.data(), encodedSize) == Kernel::LZ4EncodeResult::Success);
        ASSERT_TRUE(Kernel::DecodeLZ4Block(encoded.data(), encodedSize, decoded.data(), size) == Kernel::LZ4DecodeResult::Success);
        EXPECT_EQ(decoded, input);
    }
}

TEST(LZ4Tests, RejectsInvalidOffset)
{    const uint8_t badOffset[] = {0x10, 'x', 0, 0};
    uint8_t decoded[8] = {};
    ASSERT_TRUE(Kernel::DecodeLZ4Block(badOffset, sizeof(badOffset), decoded, 5) == Kernel::LZ4DecodeResult::MalformedInput);
}

TEST(LZ4Tests, RejectsOutputSizeMismatch)
{    uint8_t decoded[8] = {};
    const uint8_t shortInput[] = {0x10, 'x'};
    ASSERT_TRUE(Kernel::DecodeLZ4Block(shortInput, sizeof(shortInput), decoded, 2) == Kernel::LZ4DecodeResult::OutputSizeMismatch);
}

TEST(LZ4Tests, RejectsOversizeInput)
{    uint8_t decoded[8] = {};
    size_t outputSize = 1;
    const std::array<uint8_t, 4097> tooLarge{};
    ASSERT_TRUE(Kernel::EncodeLZ4Block(tooLarge.data(), tooLarge.size(), decoded, outputSize) == Kernel::LZ4EncodeResult::InputTooLarge);
}
