#include "ECUService_BAM.h"
#include <gtest/gtest.h>
#include <vector>

namespace {
constexpr std::array<uint8_t, 8> password{0xFE,0xED,0xFA,0xCE,0xCA,0xFE,0xBE,0xEF};
}

TEST(BAMTests, DownloadsInOrderAndRequiresReady)
{
    std::vector<std::vector<uint8_t>> frames;
    bool ready = false;
    ECUService_BAM service([&](uint32_t tx, uint32_t rx, const uint8_t *data, size_t length) {
        EXPECT_TRUE(tx == rx + 0x10);
        frames.emplace_back(data, data + length);
        return ECU_SERVICE_ERROR_NONE;
    }, [&] { ready = true; return true; }, password, 0x40000000, 16);
    uint8_t data[16]{};
    EXPECT_TRUE(service.WriteMemory(0x40000008, data, 16) != ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(service.ExecuteMemory(0x40000000) != ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(service.UnlockECU() == ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(frames.size() == 2); // Password and header in the same operation.
    EXPECT_TRUE(service.EnableProgrammingMode() == ECU_SERVICE_ERROR_NONE);
    ASSERT_EQ(frames.size(), 2U); // The common loader's call is a no-op.

    EXPECT_TRUE(frames[0] == std::vector<uint8_t>(password.begin(), password.end()));
    EXPECT_TRUE(frames[1] == std::vector<uint8_t>({0x40,0,0,0,0,0,0,16}));
    EXPECT_TRUE(service.WriteMemory(0x40000008, data, 8) != ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(service.WriteMemory(0x40000000, data, 8) == ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(!ready);
    EXPECT_TRUE(service.ExecuteMemory(0x40000000) != ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(service.WriteMemory(0x40000008, data + 8, 8) == ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(ready);
    EXPECT_TRUE(service.ExecuteMemory(0x40000000) == ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(service.ExecuteMemory(0x40000000) != ECU_SERVICE_ERROR_NONE);
}

TEST(BAMTests, MissingEchoInvalidatesTheDownload)
{
    ECUService_BAM failed([](auto, auto, auto, auto) { return ECU_SERVICE_ERROR_TIMEOUT; }, [] { return true; }, password, 0x40000000, 16);
    EXPECT_TRUE(failed.UnlockECU() == ECU_SERVICE_ERROR_TIMEOUT);
    EXPECT_TRUE(failed.UnlockECU() != ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(failed.EnableProgrammingMode() != ECU_SERVICE_ERROR_NONE);
}

TEST(BAMTests, FinalEchoDoesNotReplaceKernelReady)
{
    uint8_t data[16]{};
    ECUService_BAM noKernel([](auto, auto, auto, auto) { return ECU_SERVICE_ERROR_NONE; }, [] { return false; }, password, 0x40000000, 16);
    EXPECT_TRUE(noKernel.UnlockECU() == ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(noKernel.EnableProgrammingMode() == ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(noKernel.WriteMemory(0x40000000, data, 16) == ECU_SERVICE_ERROR_TIMEOUT);
    EXPECT_TRUE(noKernel.ExecuteMemory(0x40000000) != ECU_SERVICE_ERROR_NONE);
}

TEST(BAMTests, FirstWriteStartsTheDownload)
{
    uint8_t data[16]{};
    std::vector<uint32_t> identifiers;
    ECUService_BAM atomicStart([&](uint32_t tx, auto, auto, auto) {
        identifiers.push_back(tx); return ECU_SERVICE_ERROR_NONE;
    }, [] { return true; }, password, 0x40010000, 16);
    EXPECT_TRUE(atomicStart.WriteMemory(0x40010008, data, 8) != ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(identifiers.empty());
    EXPECT_TRUE(atomicStart.WriteMemory(0x40010000, data, 16) == ECU_SERVICE_ERROR_NONE);
    EXPECT_TRUE(identifiers == std::vector<uint32_t>({0x11,0x12,0x13,0x13}));
    EXPECT_TRUE(atomicStart.ExecuteMemory(0x40010000) == ECU_SERVICE_ERROR_NONE);
}

TEST(BAMTests, EncodesVleInTheLengthWord)
{
    uint8_t data[16]{};
    ECUService_BAM vle([&](uint32_t tx, auto, const uint8_t *bytes, size_t length) {
        if (tx == 0x12) EXPECT_TRUE(std::vector<uint8_t>(bytes,bytes+length) == std::vector<uint8_t>({0x40,0,0xF0,0,0x80,0,0,16}));
        return ECU_SERVICE_ERROR_NONE;
    }, [] {return true;}, password, 0x4000F000, 16, true);
    EXPECT_TRUE(vle.WriteMemory(0x4000F000, data, 16) == ECU_SERVICE_ERROR_NONE);
}
