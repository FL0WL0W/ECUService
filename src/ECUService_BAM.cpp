#include "ECUService_BAM.h"
#include "E92BookELoader.h"
#include "E39BookELoader.h"
#include "E78BookELoader.h"
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace {
constexpr uint32_t sblAddress = 0x4000F000;
constexpr uint32_t kernelAddress = 0x40010000;
constexpr std::size_t kernelCapacity = 0x10000;
constexpr uint32_t streamTimeoutMs = 12;
static_assert(E39SblBridgeSize == sizeof(E92BookEBridge));
static_assert(sizeof(E39TinySbl) % 8 == 0 &&
    sizeof(E39TinySbl) + E39SblBridgeSize <= E39SblKernelAddress - E39SblAddress);
static_assert(E78SblBridgeSize == sizeof(E92BookEBridge));
static_assert(sizeof(E78TinySbl) % 8 == 0 &&
    sizeof(E78TinySbl) + E78SblBridgeSize <= E78SblKernelAddress - E78SblAddress);

struct BookELoader {
    uint32_t address, entry;
    std::size_t capacity;
    const uint8_t *data;
    std::size_t size;
};

const BookELoader &bookELoader(uint32_t address) {
    static constexpr BookELoader e39{E39SblAddress, E39SblKernelAddress, E39SblKernelCapacity, E39TinySbl, sizeof(E39TinySbl)};
    static constexpr BookELoader e78{E78SblAddress, E78SblKernelAddress, E78SblKernelCapacity, E78TinySbl, sizeof(E78TinySbl)};
    static constexpr BookELoader e92{sblAddress, kernelAddress, kernelCapacity, E92TinySbl, sizeof(E92TinySbl)};
    return address == e39.address ? e39 : address == e78.address ? e78 : e92;
}

static_assert(sizeof(E92TinySbl) < 240 && sizeof(E92TinySbl) % 8 == 0);
static_assert(sizeof(E92BookEBridge) % 8 == 0 && sizeof(E92BookEBridge) + sizeof(E92TinySbl) <= kernelAddress - sblAddress);
}

ECUService_BAM::ECUService_BAM(EmbeddedIOServices::ICANService &can, Delay delay, Options options,
                               std::array<uint8_t, 8> password, uint32_t address, uint32_t size)
    : can_(can), delay_(std::move(delay)), options_(options), password_(password),
      address_(address), size_(size) {
    if (!delay_ || !options_.echoTimeoutMs || options_.busNumber > 7)
        throw std::invalid_argument("Invalid BAM delay or options");
    receiveCallback_ = can_.RegisterReceiveCallBack({0, options_.busNumber}, {0, 7},
        [this](auto, auto id, auto data, uint8_t length) { Receive(id.CANIdentifier, data, length); });
}

ECUService_BAM::~ECUService_BAM() {
    can_.UnRegisterReceiveCallBack(receiveCallback_);
}

void ECUService_BAM::Receive(uint32_t id, const EmbeddedIOServices::CANData_t &data, uint8_t length) {
    if (match_ != Match::None) return;
    switch (receiveMode_) {
    case ReceiveMode::Idle:
        return;
    case ReceiveMode::StreamEcho:
        if (id == 0x001 && length == 8) {
            match_ = Match::Reset;
            return;
        }
        break;
    case ReceiveMode::Echo:
        break;
    }
    if (id == expectedId_)
        match_ = length == expectedLength_ && std::equal(data.Data, data.Data + length, expectedData_.Data)
            ? Match::Echo : Match::Mismatch;
}

ECUService_BAM::Match ECUService_BAM::Wait(uint32_t timeoutMs) {
    for (uint32_t elapsed = 0; match_ == Match::None && elapsed < timeoutMs; ++elapsed)
        delay_(1);
    receiveMode_ = ReceiveMode::Idle;
    return match_;
}

ECUServiceErrorCode ECUService_BAM::exchange(uint32_t tx, uint32_t rx, const uint8_t *data, std::size_t length) {
    state_ = State::Failed; // A failed exchange invalidates this session.
    const char *stage = tx == 0x11 ? "password" : tx == 0x12 ? "address/length header" : "kernel data";
    auto fail = [&](const char *reason) {
        receiveMode_ = ReceiveMode::Idle;
        char expected[16];
        std::snprintf(expected, sizeof(expected), "0x%03lX", (unsigned long)rx);
        failure_ = std::string("BAM ") + stage + " " + reason + " (expected echo CAN " + expected +
            "). ROM protocol position is uncertain; frame was not retried.";
        if (tx == 0x12) failure_ += " The password was echoed, but that alone does not confirm acceptance.";
        if (tx == 0x13) {
            char location[112];
            std::snprintf(location, sizeof(location), " Data address 0x%08lX; %lu bytes echoed before failure.",
                (unsigned long)(address_ + echoedBytes_), (unsigned long)echoedBytes_);
            failure_ += location;
        }
        return ECU_SERVICE_ERROR_BAD_RESPONSE;
    };
    expectedId_ = rx;
    expectedLength_ = uint8_t(length);
    std::copy_n(data, length, expectedData_.Data);
    match_ = Match::None;
    receiveMode_ = ReceiveMode::Echo;
    try {
        can_.Send({tx, options_.busNumber}, expectedData_, expectedLength_);
        const auto result = Wait(options_.echoTimeoutMs);
        if (result != Match::Echo)
            return fail(result == Match::Mismatch ? "echo mismatch" : "echo timeout");
        if (tx == 0x13) echoedBytes_ += length;
        return ECU_SERVICE_ERROR_NONE;
    } catch (const std::exception &error) {
        return fail(error.what());
    }
}

bool ECUService_BAM::StreamBookE(std::size_t length, const ReadKernel &readKernel, BookEResult &result) {
    constexpr std::size_t bridgeBytes = sizeof(E92BookEBridge);
    const auto &loader = bookELoader(address_);
    expectedId_ = 0x031;
    expectedLength_ = 8;
    try {
        for (std::size_t offset = 0; offset < loader.capacity + bridgeBytes; offset += 8) {
            expectedData_ = {};
            if (offset < bridgeBytes)
                std::copy_n(E92BookEBridge + offset, 8, expectedData_.Data);
            else if (offset - bridgeBytes < length) {
                const auto kernelOffset = offset - bridgeBytes;
                readKernel(kernelOffset, expectedData_.Data, std::min(std::size_t(8), length - kernelOffset));
            }
            ++result.frames;
            match_ = Match::None;
            receiveMode_ = ReceiveMode::StreamEcho;
            can_.Send({0x011, options_.busNumber}, expectedData_, 8, [] {});
            const auto match = Wait(streamTimeoutMs);
            if (match == Match::Echo) {
                ++result.echoed;
                continue;
            }
            if (match == Match::Reset) {
                result.restartUpload = true;
                failure_ = "BAM password echo CAN 0x001 detected during SBL stream; ECU is in BAM";
            } else if (match == Match::Mismatch) {
                failure_ = "SBL echo mismatch at frame " + std::to_string(result.frames) +
                    "; " + std::to_string(result.echoed) + " frames verified";
            } else {
                char location[160];
                std::snprintf(location, sizeof(location),
                    "SBL echo timeout at frame %lu, RAM address 0x%08lX; %lu frames verified (expected CAN 0x031)",
                    (unsigned long)result.frames, (unsigned long)(loader.entry - bridgeBytes + offset),
                    (unsigned long)result.echoed);
                failure_ = location;
            }
            return false;
        }
        return true;
    } catch (const std::exception &error) {
        receiveMode_ = ReceiveMode::Idle;
        failure_ = error.what();
        return false;
    }
}

ECUService_BAM::BookEResult ECUService_BAM::LoadBookEKernel(std::size_t length, const ReadKernel &readKernel) {
    BookEResult result;
    const auto &loader = bookELoader(address_);
    if (!length || length > loader.capacity || !readKernel || !options_.vle ||
        address_ != loader.address || size_ != loader.size || state_ != State::New) {
        failure_ = "Invalid Book E loader, request, or kernel size";
        return result;
    }
    result.sblLoaded = WriteMemory(loader.address, loader.data, loader.size) == ECU_SERVICE_ERROR_NONE;
    if (result.sblLoaded) {
        state_ = State::Failed;
        if (loader.address != sblAddress) delay_(2); // Allow the MPC5566 stub to restore CAN A.
        result.complete = StreamBookE(length, readKernel, result);
        if (result.complete) state_ = State::Loaded;
    }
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
    const uint32_t wireSize = size_ | (options_.vle ? 0x80000000U : 0);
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
    return ECU_SERVICE_ERROR_NONE;
}
ECUServiceErrorCode ECUService_BAM::ExecuteMemory(uint32_t address) {
    if (state_ != State::Loaded || address != address_) return ECU_SERVICE_ERROR_BAD_RESPONSE;
    state_ = State::Failed;
    return ECU_SERVICE_ERROR_NONE;
}
