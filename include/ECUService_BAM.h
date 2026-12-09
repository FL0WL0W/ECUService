#pragma once
#include "IECUService.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>

// CAN serial BAM. Each exchange must validate the complete raw echo.
class ECUService_BAM : public IECUService {
public:
    using Exchange = std::function<ECUServiceErrorCode(uint32_t, uint32_t, const uint8_t *, std::size_t)>;
    ECUService_BAM(Exchange exchange, std::function<bool()> ready,
                   std::array<uint8_t, 8> password, uint32_t address, uint32_t size, bool vle = false)
        : exchange_(exchange), ready_(ready), password_(password), address_(address), size_(size), vle_(vle) {}
    // Caller must have evidence the ECU reset to BAM; never replay a single frame.
    void RestartDownload() { state_ = State::New; offset_ = 0; }
    ECUServiceErrorCode Connect() override { return ECU_SERVICE_ERROR_NONE; }
    ECUServiceErrorCode Disconnect() override { return ECU_SERVICE_ERROR_NONE; }
    ECUServiceErrorCode SuppressBroadcastMessages(bool) override { return ECU_SERVICE_ERROR_NONE; }
    ECUServiceErrorCode IncreaseCommunicationSpeed() override { return ECU_SERVICE_ERROR_NONE; }
    ECUServiceErrorCode DecreaseCommunicationSpeed() override { return ECU_SERVICE_ERROR_NONE; }
    ECUServiceErrorCode UnlockECU() override;
    ECUServiceErrorCode EnableProgrammingMode() override;
    ECUServiceErrorCode WriteMemory(uint32_t, const uint8_t *, uint32_t) override;
    ECUServiceErrorCode ExecuteMemory(uint32_t) override;
private:
    enum class State { New, Unlocked, Downloading, Loaded, Failed } state_ = State::New;
    ECUServiceErrorCode exchange(uint32_t tx, uint32_t rx, const uint8_t *data, size_t length);
    Exchange exchange_;
    std::function<bool()> ready_;
    std::array<uint8_t, 8> password_;
    uint32_t address_, size_, offset_ = 0;
    bool vle_ = false;
};
