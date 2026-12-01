#ifndef ECU_SERVICE_SHA256_H
#define ECU_SERVICE_SHA256_H

#include <array>
#include <cstddef>
#include <cstdint>

std::array<std::uint8_t, 32> CalculateSHA256(const void *data, std::size_t length);

#endif
