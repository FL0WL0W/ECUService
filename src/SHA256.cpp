#include "SHA256.h"
extern "C" {
#include "sha-256.h"
}

std::array<std::uint8_t, 32> CalculateSHA256(const void *data, std::size_t length)
{
    std::array<std::uint8_t, 32> hash;
    calc_sha_256(hash.data(), data, length);
    return hash;
}
