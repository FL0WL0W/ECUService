#include "TestCommunicationService.h"
#include "ECUService_E78.h"
#include <algorithm>

class TestGMCAN : public ECUService_GMCAN
{
public:
    using ECUService_GMCAN::ECUService_GMCAN;
    using ECUService_GMCAN::SendAndWaitForResponse;
    using ECUService_GMCAN::WaitForReadyAndSend;
};

class GMCANTests : public ::testing::Test
{
protected:
    TestCommunicationService transport;
    std::function<void(uint32_t)> delay = [this](uint32_t ms) { transport.Delay(ms); };
    TestGMCAN gm{&transport, delay};
    ECUService_E78 e78{&transport, delay};
};

TEST_F(GMCANTests, ConnectConsumesResponse)
{
    transport.onSend = [&](const auto &request) {
        ASSERT_TRUE((request == std::vector<uint8_t>{0x1A, 0xC9}));
        transport.Reply({0x5A, 0xC9, 1, 2, 3, 4});
        EXPECT_EQ(transport.consumed, 6U);
    };
    ASSERT_TRUE(gm.Connect() == ECU_SERVICE_ERROR_NONE);
    EXPECT_EQ(transport.CallbackCount(), 0U);
}

TEST_F(GMCANTests, RAMDownloadUsesDescendingBlocks)
{
    transport.onSend = [&](const auto &request) {
        transport.Reply({static_cast<uint8_t>(request[0] + 0x40)});
        EXPECT_EQ(transport.consumed, 1U);
    };
    const std::vector<uint8_t> data(4090, 0xA5);
    transport.sent.clear();
    ASSERT_TRUE(gm.WriteMemory(0x40014000, data.data(), data.size()) == ECU_SERVICE_ERROR_NONE);
    ASSERT_EQ(transport.sent.size(), 4U);
    ASSERT_TRUE((transport.sent[0] == std::vector<uint8_t>{0x34, 0, 0, 0x10, 0x0C}));
    ASSERT_EQ(transport.sent[1].size(), 12U); // Tail first, then descending full blocks.
    ASSERT_TRUE((std::vector<uint8_t>(transport.sent[1].begin(), transport.sent[1].begin() + 6) ==
            std::vector<uint8_t>{0x36, 0, 0x40, 0x01, 0x4F, 0xF4}));
    ASSERT_TRUE(transport.sent[3][4] == 0x40 && transport.sent[3][5] == 0);
}

TEST_F(GMCANTests, ReadSplitsAt16BitLength)
{
    transport.sent.clear();
    transport.onSend = [&](const auto &request) {
        const uint32_t length = (request[5] << 8) | request[6];
        std::vector<uint8_t> response{0x63, request[1], request[2], request[3], request[4]};
        response.resize(length + 5, 0x5A);
        transport.Reply(response);
    };
    std::vector<uint8_t> memory(65536);
    ASSERT_TRUE(gm.ReadMemory(0x100000, memory.data(), memory.size()) == ECU_SERVICE_ERROR_NONE);
    ASSERT_TRUE(transport.sent.size() == 2 && memory.front() == 0x5A && memory.back() == 0x5A);
}

TEST_F(GMCANTests, ResponseTimeoutDoesNotWrap)
{
    transport.onSend = {};
    transport.elapsed = 0;
    uint8_t request[] = {0x28};
    ASSERT_TRUE(gm.SendAndWaitForResponse(request, 1, [](const void*, size_t, ECUServiceErrorCode*) { return false; }, 5000) == ECU_SERVICE_ERROR_TIMEOUT);
    ASSERT_TRUE(transport.elapsed >= 5000 && transport.elapsed <= 5010);
    EXPECT_EQ(transport.CallbackCount(), 0U);
}

TEST_F(GMCANTests, ReadinessTimeoutDoesNotWrap)
{
    uint8_t request[] = {0x28};
    transport.elapsed = 0;
    transport.ready = false;
    gm.WaitForReadyAndSend(request, 1, 5000);
    ASSERT_TRUE(transport.elapsed >= 5000 && transport.elapsed <= 5010);
    transport.ready = true;
}

TEST_F(GMCANTests, UnlockSendsExpectedKey)
{
    transport.onSend = [&](const auto &message) {
        if(message[1] == 1) transport.Reply({0x67, 1, 0x12, 0x34});
        else { ASSERT_TRUE((message == std::vector<uint8_t>{0x27, 2, 0xB1, 0xCF})); transport.Reply({0x67, 2}); }
    };
    ASSERT_TRUE(e78.UnlockECU() == ECU_SERVICE_ERROR_NONE);
    EXPECT_EQ(transport.CallbackCount(), 0U);
}

TEST_F(GMCANTests, TruncatedSeedResponseTimesOut)
{
    transport.onSend = [&](const auto&) { transport.Reply({0x7F, 0x27}); };
    ASSERT_TRUE(e78.UnlockECU() == ECU_SERVICE_ERROR_TIMEOUT);
}

TEST_F(GMCANTests, TruncatedKeyResponseTimesOut)
{
    transport.onSend = [&](const auto &message) {
        transport.Reply(message[1] == 1 ? std::vector<uint8_t>{0x67, 1, 0x12, 0x34} : std::vector<uint8_t>{0x7F, 0x27});
    };
    ASSERT_TRUE(e78.UnlockECU() == ECU_SERVICE_ERROR_TIMEOUT);
    EXPECT_EQ(transport.CallbackCount(), 0U);
}
