#include "TestCommunicationService.h"
#include "SHA256.h"
#include "ECUService_E38.h"
#include "ECUService_E78.h"
#include "ECUService_E92.h"
#include <string>
#include <array>

template<class Service> class TestECU : public Service
{
public:
    using Service::Service;
    using Service::SeedKeyAlgorithm;
};

std::string Hex(const std::array<uint8_t, 32> &hash)
{
    std::string result;
    for(auto byte : hash) {
        result += "0123456789abcdef"[byte >> 4];
        result += "0123456789abcdef"[byte & 15];
    }
    return result;
}

class CryptoTests : public ::testing::Test
{
protected:
    TestCommunicationService transport;
    std::function<void(uint32_t)> delay = [this](uint32_t ms) { transport.Delay(ms); };
    TestECU<ECUService_E78> e78{&transport, delay};
    TestECU<ECUService_E38> e38{&transport, delay};
    TestECU<ECUService_E92> e92{&transport, delay};
    const uint8_t seed[2] = {0x12, 0x34};
    uint8_t key[5] = {};
};

TEST_F(CryptoTests, EmptySHA256)
{
    ASSERT_TRUE(Hex(CalculateSHA256("", 0)) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST_F(CryptoTests, SHA256KnownVector)
{    ASSERT_TRUE(Hex(CalculateSHA256("abc", 3)) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_F(CryptoTests, MillionByteSHA256)
{    const std::string million(1000000, 'a');
    ASSERT_TRUE(Hex(CalculateSHA256(million.data(), million.size())) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_F(CryptoTests, E78TwoByteSeed)
{
    ASSERT_TRUE(e78.SeedKeyAlgorithm(key, seed, 2) == ECU_SERVICE_ERROR_NONE);
    ASSERT_TRUE(key[0] == 0xB1 && key[1] == 0xCF);
}

TEST_F(CryptoTests, E38TwoByteSeed)
{
    ASSERT_TRUE(e38.SeedKeyAlgorithm(key, seed, 2) == ECU_SERVICE_ERROR_NONE);
    ASSERT_TRUE(key[0] == 0x96 && key[1] == 0xCE);
}

TEST_F(CryptoTests, E92TwoByteSeed)
{
    ASSERT_TRUE(e92.SeedKeyAlgorithm(key, seed, 2) == ECU_SERVICE_ERROR_NONE);
    ASSERT_TRUE(key[0] == 0xB3 && key[1] == 0x43);
}

TEST_F(CryptoTests, E78FiveByteSeeds)
{
    const std::array<std::array<uint8_t, 5>, 3> expected = {{
        {0xB0, 0x1F, 0x7F, 0x63, 0x07}, {0xAF, 0xCE, 0x4B, 0xB8, 0x5C}, {0xC0, 0xA2, 0xFE, 0x55, 0xC9}
    }};
    const uint8_t rounds[] = {0, 10, 11};
    for(size_t i = 0; i < 3; ++i) {
        const uint8_t longSeed[] = {0x12, 0x34, 0x56, 0x78, rounds[i]};
        ASSERT_TRUE(e78.SeedKeyAlgorithm(key, longSeed, 5) == ECU_SERVICE_ERROR_NONE);
        ASSERT_TRUE(std::equal(key, key + 5, expected[i].begin()));
    }
}

TEST_F(CryptoTests, UnsupportedSeedLengths)
{
    ASSERT_TRUE(e78.SeedKeyAlgorithm(key, seed, 1) == ECU_SERVICE_ERROR_FUNCTION_NOT_IMPLEMENTED);
    ASSERT_TRUE(e92.SeedKeyAlgorithm(key, seed, 5) == ECU_SERVICE_ERROR_FUNCTION_NOT_IMPLEMENTED);
}
