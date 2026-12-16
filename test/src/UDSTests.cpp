#include "TestCommunicationService.h"
#include "UDS.h"
#include "LZ4.h"
#include <algorithm>

class UDSTests : public ::testing::Test
{
protected:
    TestCommunicationService transport;
    std::function<void(uint32_t)> delay = [this](uint32_t ms) { transport.Delay(ms); };
    UDS uds{&transport, delay, 5, 20};
};

TEST_F(UDSTests, PositiveResponseConsumesBytes)
{
    transport.onSend = [&](const auto &request) {
        ASSERT_TRUE((request == std::vector<uint8_t>{0x22, 0xF1, 0x90}));
        transport.Reply({0x62, 0xF1, 0x90, 'V', 'I', 'N'});
        EXPECT_EQ(transport.consumed, 6U);
    };
    auto response = uds.ReadDataByIdentifier({0xF190});
    ASSERT_TRUE(response.Ok() && (response.payload == std::vector<uint8_t>{0xF1, 0x90, 'V', 'I', 'N'}));
    EXPECT_EQ(transport.CallbackCount(), 0U);
}

TEST_F(UDSTests, ProbeKernelRequiresExactSignatureAndVersion)
{
    transport.onSend = [&](const auto &request) {
        EXPECT_EQ(request, (std::vector<uint8_t>{0x22, 0xF1, 0xA0}));
        transport.Reply({0x62, 0xF1, 0xA0, 'M', 'P', 'K', 1});
    };
    EXPECT_TRUE(uds.ProbeKernel());

    transport.onSend = [&](const auto&) { transport.Reply({0x62, 0xF1, 0xA0, 'M', 'P', 'K', 2}); };
    EXPECT_FALSE(uds.ProbeKernel());
    transport.onSend = [&](const auto&) { transport.Reply({0x62, 0xF1, 0xA0, 'M', 'P', 'K'}); };
    EXPECT_FALSE(uds.ProbeKernel());
    transport.onSend = [&](const auto&) { transport.Reply({0x7F, 0x22, 0x31}); };
    EXPECT_FALSE(uds.ProbeKernel());
    transport.onSend = {};
    EXPECT_FALSE(uds.ProbeKernel());
    EXPECT_EQ(transport.CallbackCount(), 0U);
}

TEST_F(UDSTests, KernelProbeUsesShortTimeoutEvenOnResponsePending)
{
    transport.onSend = [&](const auto&) { transport.Reply({0x7F, 0x22, 0x78}); };
    EXPECT_FALSE(uds.ProbeKernel(2));
    EXPECT_EQ(transport.elapsed, 2U);
    EXPECT_EQ(transport.CallbackCount(), 0U);
}

TEST_F(UDSTests, NegativeResponse)
{
    transport.onSend = [&](const auto&) { transport.Reply({0x7F, 0x22, 0x31}); EXPECT_EQ(transport.consumed, 3U); };
    auto response = uds.ReadDataByIdentifier({0xF190});
    ASSERT_TRUE(response.status == UDSStatus::NegativeResponse && response.negativeResponseCode == 0x31);
}

TEST_F(UDSTests, PendingExtendsResponseTimeout)
{
    transport.onSend = [&](const auto&) { transport.Reply({0x7F, 0x22, 0x78}); EXPECT_EQ(transport.consumed, 3U); };
    transport.onDelay = [&](uint32_t) { if(transport.elapsed == 10) transport.Reply({0x62, 0xF1, 0x90}); };
    ASSERT_TRUE(uds.ReadDataByIdentifier({0xF190}).Ok());
}

TEST_F(UDSTests, ResponseTimeoutCleansUpCallback)
{
    transport.onDelay = {};
    transport.onSend = {};
    transport.elapsed = 0;
    ASSERT_TRUE(uds.ReadDataByIdentifier({0xF190}).status == UDSStatus::Timeout);
    EXPECT_EQ(transport.CallbackCount(), 0U);
}

TEST_F(UDSTests, NotReadyDoesNotSend)
{
    transport.ready = false;
    transport.sent.clear();
    ASSERT_TRUE(uds.TesterPresent().status == UDSStatus::Timeout);
    ASSERT_TRUE(transport.sent.empty() && transport.CallbackCount() == 0);
    transport.ready = true;
}

TEST_F(UDSTests, ReadsFlashBlockMap)
{
    transport.onSend = [&](const auto &request) {
        ASSERT_TRUE((request == std::vector<uint8_t>{0x31, 1, 0xFF, 0}));
        for(uint8_t id = 0; id < 2; ++id) {
            std::vector<uint8_t> block{0x71, 1, 0xFF, 0, 2, id, 0, id, 0, 0, 0, 1, 0, 0};
            block.resize(46, id + 1);
            transport.Reply(block);
            EXPECT_EQ(transport.consumed, 46U);
        }
    };
    std::vector<UDSFlashBlock> blocks;
    ASSERT_TRUE(uds.GetFlashBlockMap(blocks).Ok());
    ASSERT_TRUE(blocks.size() == 2 && blocks[1].address == 0x10000 && blocks[1].length == 0x10000 && blocks[1].sha256[0] == 2);
}

TEST_F(UDSTests, RejectsOutOfOrderFlashBlock)
{
    std::vector<UDSFlashBlock> blocks;
    transport.onSend = [&](const auto&) {
        std::vector<uint8_t> block(46);
        block[0] = 0x71; block[1] = 1; block[2] = 0xFF; block[4] = 2; block[5] = 1;
        transport.Reply(block);
    };
    ASSERT_TRUE(uds.GetFlashBlockMap(blocks).status == UDSStatus::InvalidArgument);
    EXPECT_EQ(transport.CallbackCount(), 0U);
}

TEST_F(UDSTests, RawTransferAfterCompressionFallback)
{
    // Kernel erase acknowledgement and raw fallback when compression is rejected.
    transport.onSend = [&](const auto &request) {
        if(request[0] == 0x31) transport.Reply({0x71, 1, 0xFF, 1, 3, 0});
        else if(request[0] == 0x34 && request[1] == 0x10) transport.Reply({0x7F, 0x34, 0x31});
        else if(request[0] == 0x34) transport.Reply({0x74, 0x20, 0x10, 0});
        else if(request[0] == 0x36) { ASSERT_TRUE((request == std::vector<uint8_t>{0x36, 255, 1, 2, 3})); transport.Reply({0x76, 255}); }
        else transport.Reply({0x77});
    };
    ASSERT_TRUE(uds.QueueEraseFlashBlock(3).Ok());
    ASSERT_TRUE(uds.RequestDownload(0x80000, 0x20000).Ok());
    ASSERT_TRUE(!uds.UsesLZ4Compression() && uds.MaximumBlockLength() == 4096);
    ASSERT_TRUE(uds.TransferData(255, {1, 2, 3}).Ok());
    ASSERT_TRUE(uds.RequestTransferExit().Ok());
    EXPECT_EQ(uds.MaximumBlockLength(), 0U);
}

TEST_F(UDSTests, CompressedTransfersInBothDirections)
{
    // Compressed transfers preserve data and sequence numbers in both directions.
    const std::vector<uint8_t> plain(4096, 0xA5);
    transport.onSend = [&](const auto &request) {
        if(request[0] == 0x34) transport.Reply({0x74, 0x20, 0x10, 0});
        else if(request[0] == 0x35) transport.Reply({0x75, 0x20, 0x10, 0});
        else if(request[0] == 0x36 && request.size() > 2) {
            ASSERT_TRUE(request[1] == 0 && request[2] == 0x10 && request[3] == 0);
            std::vector<uint8_t> decoded(4096);
            ASSERT_TRUE(Kernel::DecodeLZ4Block(request.data() + 4, request.size() - 4, decoded.data(), decoded.size()) == Kernel::LZ4DecodeResult::Success);
            EXPECT_EQ(decoded, plain);
            transport.Reply({0x76, 0});
        } else {
            std::vector<uint8_t> encoded(4096);
            size_t size = encoded.size() - 4;
            ASSERT_TRUE(Kernel::EncodeLZ4Block(plain.data(), plain.size(), encoded.data() + 4, size) == Kernel::LZ4EncodeResult::Success);
            encoded[0] = 0x76; encoded[1] = request[1]; encoded[2] = 0x10; encoded[3] = 0;
            encoded.resize(size + 4);
            transport.Reply(encoded);
        }
    };
    ASSERT_TRUE(uds.RequestDownload(0x80000, plain.size()).Ok());
    ASSERT_TRUE(uds.UsesLZ4Compression());
    ASSERT_TRUE(uds.TransferData(0, plain).Ok());
    ASSERT_TRUE(uds.RequestUpload(0x80000, plain.size()).Ok());
    auto response = uds.TransferData(1);
    ASSERT_TRUE(response.Ok() && response.payload[0] == 1 && response.payload.size() == plain.size() + 1);
    ASSERT_TRUE(std::equal(plain.begin(), plain.end(), response.payload.begin() + 1));
}

TEST_F(UDSTests, RejectsAddressOutsideEncoding)
{
    ASSERT_TRUE(uds.ReadMemoryByAddress(1ULL << 32, 1, 4, 4).status == UDSStatus::InvalidArgument);
    EXPECT_EQ(transport.CallbackCount(), 0U);
}
