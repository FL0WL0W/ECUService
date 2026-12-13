#include "ECUService_E39.h"
#include <cstring>
#include <algorithm>
#include "SHA256.h"
extern "C" {
#include "aes.h"
}

using namespace EmbeddedIOServices;

ECUService_E39::ECUService_E39(ICommunicationService *ecuISOTPService, std::function<void(uint32_t)> delay)
    : ECUService_GMCAN(ecuISOTPService, delay)
{
}

ECUService_E39::~ECUService_E39()
{
}

ECUServiceErrorCode ECUService_E39::SeedKeyAlgorithm(uint8_t *key, const uint8_t *seed, uint8_t seedLength)
{
    if(seedLength == 2)
    {
        uint16_t u16key = seed[1] | seed[0] << 8;
        u16key = (u16key - 0x93B0) & 0xFFFF; //subtract magic
        u16key = ((u16key >> 8) | (u16key << 8)) & 0xFFFF; //swap
        u16key = (u16key + 0xDD26) & 0xFFFF; //add magic
        u16key = ((u16key << 9) | (u16key >> 7)) & 0xFFFF; //shift
        u16key = (u16key + 0x7454) & 0xFFFF; //add magic
        key[0] = static_cast<uint8_t>(u16key >> 8);
        key[1] = static_cast<uint8_t>(u16key & 0xFF);
    }
    else if(seedLength == 5)
    {
        const uint8_t iterations = 10 - seed[4];
        uint8_t secret[32] = {
            0x64, 0xA9, 0xCA, 0x83, 0x83, 0x26, 0x76, 0xA8,
            0x99, 0xBA, 0x78, 0x13, 0x87, 0xD3, 0x5E, 0xB7,
            0x6C, 0xB8, 0xA6, 0x3F, 0x68, 0x01, 0xE1, 0x67,
            0xB9, 0x5B, 0x54, 0x10, 0xBA, 0x9F, 0x2D, 0x41
        };

        for (int i = 0; i < iterations; i++) {
            const auto hash = CalculateSHA256(secret, sizeof(secret));
            memcpy(secret, hash.data(), sizeof(secret));
        }

        uint8_t block[16];
        memset(block, 0xFF, 11);
        memcpy(block + 11, seed, 5);

        AES_ctx context;
        AES_init_ctx(&context, secret);
        AES_ECB_encrypt(&context, block);
        memcpy(key, block, 5);
    }
    else
    {
        // Invalid seed length
        return ECU_SERVICE_ERROR_FUNCTION_NOT_IMPLEMENTED; 
    }
    return ECU_SERVICE_ERROR_NONE;
}