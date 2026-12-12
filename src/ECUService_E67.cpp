#include "ECUService_E67.h"
#include <cstring>
#include <algorithm>

using namespace EmbeddedIOServices;

ECUService_E67::ECUService_E67(ICommunicationService *ecuISOTPService, std::function<void(uint32_t)> delay)
    : ECUService_GMCAN(ecuISOTPService, delay)
{
    _kernelLoadAddress = 0x003FC430;
    _kernelRunAddress = 0x003FC434;
}

ECUService_E67::~ECUService_E67()
{
}

ECUServiceErrorCode ECUService_E67::SeedKeyAlgorithm(uint8_t *key, const uint8_t *seed, uint8_t seedLength)
{
    if(seedLength == 2)
    {
        uint16_t u16key = seed[1] | (seed[0] << 8);
        u16key = ((u16key << 6) | (u16key >> 10)) & 0xFFFF; //shift
        u16key = ((u16key << 8) | (u16key >> 8)) & 0xFFFF; //swap
        u16key = (u16key + 0xAA17) & 0xFFFF; //add magic
        u16key = ((u16key << 14) | (u16key >> 2)) & 0xFFFF; //shift
        u16key = (u16key + 0x2A8E) & 0xFFFF; //add magic
        key[0] = static_cast<uint8_t>(u16key >> 8);
        key[1] = static_cast<uint8_t>(u16key & 0xFF);
    }
    else
    {
        // Invalid seed length
        return ECU_SERVICE_ERROR_FUNCTION_NOT_IMPLEMENTED; 
    }
    return ECU_SERVICE_ERROR_NONE;
}