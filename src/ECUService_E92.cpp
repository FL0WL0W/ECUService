#include "ECUService_E92.h"
#include <cstring>
#include <algorithm>
#include "SHA256.h"
extern "C" {
#include "aes.h"
}

using namespace EmbeddedIOServices;

ECUService_E92::ECUService_E92(ICommunicationService *ecuISOTPService, std::function<void(uint32_t)> delay)
    : ECUService_GMCAN(ecuISOTPService, delay)
{
}

ECUService_E92::~ECUService_E92()
{
}

ECUServiceErrorCode ECUService_E92::SeedKeyAlgorithm(uint8_t *key, const uint8_t *seed, uint8_t seedLength)
{
    if(seedLength == 2)
    {
        uint16_t u16key = seed[0] | seed[1] << 8; //swap
        u16key = (u16key + 0xA442) & 0xFFFF; //add magic
        u16key = ((u16key >> 4) | (u16key << 12)) & 0xFFFF; //ror4
        u16key = (u16key + 0xFF37) & 0xFFFF; //add magic
        u16key = (~u16key) & 0xFFFF;  // bitwise not
        key[0] = static_cast<uint8_t>(u16key >> 8);
        key[1] = static_cast<uint8_t>(u16key & 0xFF);
    }
    else if(seedLength == 5)
    {
        const uint8_t iterations = 10 - seed[4];
        uint8_t secret[32] = {
            0xB2, 0x0A, 0x9B, 0x0F, 0xA9, 0xEC, 0x28, 0x3C,
            0xFC, 0x49, 0xAC, 0x02, 0x6A, 0x7C, 0xA5, 0x2F,
            0x2A, 0xB0, 0xB6, 0x81, 0x54, 0x78, 0xCB, 0x18,
            0xD9, 0x8E, 0x85, 0xC4, 0x48, 0xB8, 0xAC, 0xFD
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