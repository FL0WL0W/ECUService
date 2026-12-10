#include "ECUService_BAM.h"
#include <gtest/gtest.h>
#include <vector>

using namespace EmbeddedIOServices;

namespace {
constexpr std::array<uint8_t, 8> password{0xFE,0xED,0xFA,0xCE,0xCA,0xFE,0xBE,0xEF};

class FakeCAN : public ICANService {
public:
    void Send(CANIdentifier_t id, CANData_t data, uint8_t length,
              can_send_completion_callback_t completion) override {
        EXPECT_EQ(id.CANBusNumber, 0);
        identifiers.push_back(id.CANIdentifier);
        frames.emplace_back(data.Data, data.Data + length);
        if (completion) completion();
        if (!echo) return;
        const auto reply = CANIdentifier_t{id.CANIdentifier - 0x10, 0};
        Receive({reply.CANIdentifier, 1}, data, length); // Different CAN bus.
        if (corrupt) data.Data[0] ^= 1;
        Receive(reply, data, length);
    }

    bool echo = true, corrupt = false;
    std::vector<uint32_t> identifiers;
    std::vector<std::vector<uint8_t>> frames;
};

class BAMTests : public ::testing::Test {
protected:
    ECUService_BAM::Delay delay() {
        return [this](uint32_t ms) { waited += ms; };
    }

    FakeCAN can;
    uint32_t waited = 0;
    uint8_t data[16]{};
};
}

TEST_F(BAMTests, DownloadsInOrder)
{
    ECUService_BAM loader(can, delay(), {}, password, 0x40000000, 16);
    EXPECT_NE(loader.WriteMemory(0x40000008, data, 16), ECU_SERVICE_ERROR_NONE);
    EXPECT_NE(loader.ExecuteMemory(0x40000000), ECU_SERVICE_ERROR_NONE);
    ASSERT_EQ(loader.UnlockECU(), ECU_SERVICE_ERROR_NONE);
    ASSERT_EQ(can.frames.size(), 2U);
    EXPECT_EQ(loader.EnableProgrammingMode(), ECU_SERVICE_ERROR_NONE);
    ASSERT_EQ(can.frames.size(), 2U);
    EXPECT_EQ(can.frames[0], (std::vector<uint8_t>{password.begin(), password.end()}));
    EXPECT_EQ(can.frames[1], (std::vector<uint8_t>{0x40,0,0,0,0,0,0,16}));
    EXPECT_NE(loader.WriteMemory(0x40000008, data, 8), ECU_SERVICE_ERROR_NONE);
    EXPECT_EQ(loader.WriteMemory(0x40000000, data, 8), ECU_SERVICE_ERROR_NONE);
    EXPECT_EQ(waited, 0U);
    EXPECT_NE(loader.ExecuteMemory(0x40000000), ECU_SERVICE_ERROR_NONE);
    EXPECT_EQ(loader.WriteMemory(0x40000008, data + 8, 8), ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(loader.DownloadComplete());
    EXPECT_EQ(loader.ExecuteMemory(0x40000000), ECU_SERVICE_ERROR_NONE);
    EXPECT_NE(loader.ExecuteMemory(0x40000000), ECU_SERVICE_ERROR_NONE);
}

TEST_F(BAMTests, MissingOrMismatchedEchoInvalidatesTheDownload)
{
    for (bool corrupt : {false, true}) {
        can.echo = can.corrupt = corrupt;
        can.frames.clear();
        ECUService_BAM loader(can, delay(), {}, password, 0x40000000, 16);
        EXPECT_NE(loader.UnlockECU(), ECU_SERVICE_ERROR_NONE);
        EXPECT_NE(loader.UnlockECU(), ECU_SERVICE_ERROR_NONE);
        EXPECT_NE(loader.EnableProgrammingMode(), ECU_SERVICE_ERROR_NONE);
        EXPECT_EQ(can.frames.size(), 1U);
        EXPECT_NE(loader.Failure().find(corrupt ? "echo mismatch" : "echo timeout"), std::string::npos);
        EXPECT_EQ(loader.Failure().find("FEED"), std::string::npos);
    }
}

TEST_F(BAMTests, MissingFinalEchoPreventsCompletion)
{
    ECUService_BAM loader(can, delay(), {}, password, 0x40000000, 16);
    ASSERT_EQ(loader.WriteMemory(0x40000000, data, 8), ECU_SERVICE_ERROR_NONE);
    can.echo = false;
    EXPECT_NE(loader.WriteMemory(0x40000008, data, 8), ECU_SERVICE_ERROR_NONE);
    EXPECT_FALSE(loader.DownloadComplete());
    EXPECT_NE(loader.ExecuteMemory(0x40000000), ECU_SERVICE_ERROR_NONE);
    EXPECT_EQ(waited, 20U);
}

TEST_F(BAMTests, FirstWriteStartsTheDownload)
{
    ECUService_BAM loader(can, delay(), {}, password, 0x40010000, 16);
    EXPECT_NE(loader.WriteMemory(0x40010008, data, 8), ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(can.identifiers.empty());
    EXPECT_EQ(loader.WriteMemory(0x40010000, data, 16), ECU_SERVICE_ERROR_NONE);
    EXPECT_EQ(can.identifiers, (std::vector<uint32_t>{0x11,0x12,0x13,0x13}));
}

TEST_F(BAMTests, EncodesVleInTheLengthWord)
{
    ECUService_BAM::Options options;
    options.vle = true;
    ECUService_BAM loader(can, delay(), options, password, 0x4000F000, 16);
    ASSERT_EQ(loader.WriteMemory(0x4000F000, data, 16), ECU_SERVICE_ERROR_NONE);
    ASSERT_GE(can.frames.size(), 2U);
    EXPECT_EQ(can.frames[1], (std::vector<uint8_t>{0x40,0,0xF0,0,0x80,0,0,16}));
    EXPECT_EQ(waited, 0U);
}
