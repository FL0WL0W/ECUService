#include "ECUService_BAM.h"
#include <algorithm>

ECUServiceErrorCode ECUService_BAM::exchange(uint32_t tx, uint32_t rx, const uint8_t *data, std::size_t length) {
    state_ = State::Failed; // A failed exchange invalidates this session.
    auto result = exchange_(tx, rx, data, length);
    return result;
}
ECUServiceErrorCode ECUService_BAM::UnlockECU() {
    if (state_ != State::New) return ECU_SERVICE_ERROR_BAD_RESPONSE;
    auto result = exchange(0x11, 1, password_.data(), 8);
    if (result != ECU_SERVICE_ERROR_NONE) return result;
    state_ = State::Unlocked;
    // Keep the password and header exchange local. A browser round trip here
    // can leave the MCU waiting through a watchdog reset between protocol steps.
    return EnableProgrammingMode();
}
ECUServiceErrorCode ECUService_BAM::EnableProgrammingMode() {
    // The common loader still calls this after UnlockECU. The BAM header has
    // already been echoed by then; never send it a second time.
    if (state_ == State::Downloading && offset_ == 0) return ECU_SERVICE_ERROR_NONE;
    if (state_ != State::Unlocked || !size_ || address_ % 8 || size_ % 8)
        return ECU_SERVICE_ERROR_BAD_RESPONSE;
    uint8_t header[8];
    const uint32_t wireSize = size_ | (vle_ ? 0x80000000U : 0);
    for (unsigned i = 0; i < 4; ++i) {
        header[i] = address_ >> (24 - i * 8);
        header[i + 4] = wireSize >> (24 - i * 8);
    }
    auto result = exchange(0x12, 2, header, 8);
    if (result == ECU_SERVICE_ERROR_NONE) state_ = State::Downloading;
    return result;
}
ECUServiceErrorCode ECUService_BAM::WriteMemory(uint32_t address, const uint8_t *data, uint32_t length) {
    // Begin only after the first payload has arrived in full. This keeps the
    // password, header and first data frame within one local HTTP operation.
    // Explicit UnlockECU remains supported for older clients.
    if (state_ == State::New && data && length && address == address_ && length <= size_) {
        auto result = UnlockECU();
        if (result != ECU_SERVICE_ERROR_NONE) return result;
    }
    if (state_ != State::Downloading || !data || !length || address != address_ + offset_ || length > size_ - offset_)
        return ECU_SERVICE_ERROR_BAD_RESPONSE;
    for (uint32_t n = 0; n < length;) {
        auto count = std::min(uint32_t(8), length - n);
        auto result = exchange(0x13, 3, data + n, count);
        if (result != ECU_SERVICE_ERROR_NONE) return result;
        n += count;
    }
    offset_ += length;
    state_ = offset_ == size_ ? State::Loaded : State::Downloading;
    if (state_ == State::Loaded) {
        state_ = State::Failed;
        if (!ready_()) return ECU_SERVICE_ERROR_TIMEOUT;
        state_ = State::Loaded;
    }
    return ECU_SERVICE_ERROR_NONE;
}
ECUServiceErrorCode ECUService_BAM::ExecuteMemory(uint32_t address) {
    if (state_ != State::Loaded || address != address_) return ECU_SERVICE_ERROR_BAD_RESPONSE;
    state_ = State::Failed;
    return ECU_SERVICE_ERROR_NONE;
}
