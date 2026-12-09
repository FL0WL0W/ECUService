#include "ECUService_BAM.h"
#include "E92BookELoader.h"
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace {
constexpr uint32_t sblAddress = 0x4000F000;
constexpr uint32_t kernelAddress = 0x40010000;
constexpr std::size_t kernelCapacity = 0x10000;
constexpr uint32_t readyBaud = 500000;
constexpr uint32_t streamTimeoutUs = 12000;
static_assert(sizeof(E92TinySbl) < 240 && sizeof(E92TinySbl) % 8 == 0);
static_assert(sizeof(E92BookEBridge) % 8 == 0 && sizeof(E92BookEBridge) + sizeof(E92TinySbl) <= kernelAddress - sblAddress);
}

ECUService_BAM::ECUService_BAM(EmbeddedIOServices::ICANService &can, Runtime runtime, Options options,
                               std::array<uint8_t, 8> password, uint32_t address, uint32_t size)
    : can_(can), runtime_(std::move(runtime)), options_(options), password_(password),
      address_(address), size_(size), baud_(options.baudRate) {
    if (!runtime_.nowUs || !runtime_.poll || !runtime_.selectBaud || !baud_ ||
        ((options_.autoBaud || options_.passwordDelayUs) && !runtime_.delayUs))
        throw std::invalid_argument("Incomplete BAM runtime");
    receiveCallback_ = can_.RegisterReceiveCallBack({0, options_.busNumber}, {0, 7},
        [this](auto, auto id, auto data, uint8_t length) { Receive(id.CANIdentifier, data, length); });
}

ECUService_BAM::~ECUService_BAM() {
    can_.UnRegisterReceiveCallBack(receiveCallback_);
}

void ECUService_BAM::RestartDownload() {
    state_ = State::New;
    offset_ = echoedBytes_ = 0;
    receiveMode_ = ReceiveMode::Idle;
    echoFailed_ = streamReset_ = false;
    ClearFailure();
}

void ECUService_BAM::Receive(uint32_t id, const EmbeddedIOServices::CANData_t &data, uint8_t length) {
    if (match_ != Match::None) return;
    switch (receiveMode_) {
    case ReceiveMode::Idle:
        return;
    case ReceiveMode::Ready:
        if (id == options_.readyId && length >= 2 && data.Data[0] == 1 && data.Data[1] == 0x99)
            match_ = Match::Echo;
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

ECUService_BAM::Match ECUService_BAM::Wait(int64_t deadline) {
    while (match_ == Match::None && runtime_.nowUs() < deadline)
        runtime_.poll();
    receiveMode_ = ReceiveMode::Idle;
    return match_;
}

void ECUService_BAM::SelectBaud(uint32_t rate) {
    runtime_.selectBaud(rate);
    baud_ = rate;
}

bool ECUService_BAM::Synchronize() {
    try {
        // The ROM measures the empty frame as GPIO and does not ACK.
        can_.Send({0, options_.busNumber}, {}, 0);
        runtime_.delayUs(334 + (60000000 + baud_ - 1) / baud_);
        return true;
    } catch (const std::exception &error) {
        failure_ = std::string("BAM autobaud training failed: ") + error.what();
        return false;
    }
}

ECUServiceErrorCode ECUService_BAM::exchange(uint32_t tx, uint32_t rx, const uint8_t *data, std::size_t length) {
    state_ = State::Failed; // A failed exchange invalidates this session.
    echoFailed_ = false;
    if (tx == 0x11 && options_.autoBaud && !Synchronize())
        return ECU_SERVICE_ERROR_BAD_RESPONSE;

    const char *stage = tx == 0x11 ? "password" : tx == 0x12 ? "address/length header" : "kernel data";
    auto fail = [&](const char *reason) {
        receiveMode_ = ReceiveMode::Idle;
        char expected[16];
        std::snprintf(expected, sizeof(expected), "0x%03lX", (unsigned long)rx);
        failure_ = std::string("BAM ") + stage + " " + reason + " (expected echo CAN " + expected +
            "; " + std::to_string(baud_) + " bit/s). ROM protocol position is uncertain; frame was not retried.";
        if (runtime_.busStatus)
            try { failure_ += " CAN " + runtime_.busStatus() + "."; } catch (...) {}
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
        const auto result = Wait(runtime_.nowUs() + options_.echoTimeoutUs);
        if (result != Match::Echo) {
            echoFailed_ = true;
            return fail(result == Match::Mismatch ? "echo mismatch" : "echo timeout");
        }
        if (tx == 0x13) echoedBytes_ += length;
        if (tx == 0x11 && options_.passwordDelayUs) runtime_.delayUs(options_.passwordDelayUs);
        return ECU_SERVICE_ERROR_NONE;
    } catch (const std::exception &error) {
        return fail(error.what());
    }
}

bool ECUService_BAM::WaitKernelReady() {
    match_ = Match::None;
    receiveMode_ = ReceiveMode::Ready;
    try {
        SelectBaud(readyBaud);
        if (Wait(runtime_.nowUs() + 5000000) == Match::Echo) return true;
        failure_ = "BAM upload complete; ready response (ISO-TP 0x99 at 500000 bit/s) timed out";
    } catch (const std::exception &error) {
        receiveMode_ = ReceiveMode::Idle;
        failure_ = error.what();
    }
    return false;
}

const char *ECUService_BAM::TxStatusName(TxStatus status) {
    switch (status) {
    case TxStatus::Acked: return "acked";
    case TxStatus::Failed: return "failed";
    case TxStatus::Timeout: return "timeout";
    case TxStatus::BusOff: return "bus-off";
    default: return "not-sent";
    }
}

bool ECUService_BAM::StreamBookE(std::size_t length, const ReadKernel &readKernel, BookEResult &result) {
    constexpr std::size_t bridgeBytes = sizeof(E92BookEBridge);
    int64_t previous = 0;
    expectedId_ = 0x031;
    expectedLength_ = 8;
    try {
        for (std::size_t offset = 0; offset < kernelCapacity + bridgeBytes; offset += 8) {
            expectedData_ = {};
            if (offset < bridgeBytes)
                std::copy_n(E92BookEBridge + offset, 8, expectedData_.Data);
            else if (offset - bridgeBytes < length) {
                const auto kernelOffset = offset - bridgeBytes;
                readKernel(kernelOffset, expectedData_.Data, std::min(std::size_t(8), length - kernelOffset));
            }
            const auto sent = runtime_.nowUs();
            if (result.frames) result.maxGapUs = std::max(result.maxGapUs, uint32_t(sent - previous));
            previous = sent;
            ++result.frames;

            match_ = Match::None;
            receiveMode_ = ReceiveMode::StreamEcho;
            can_.Send({0x011, options_.busNumber}, expectedData_, 8,
                runtime_.lastTransmit ? EmbeddedIOServices::can_send_completion_callback_t([] {}) : nullptr);
            if (runtime_.lastTransmit) {
                result.lastTx = runtime_.lastTransmit();
                if (result.lastTx.status != TxStatus::Acked) {
                    receiveMode_ = ReceiveMode::Idle;
                    if (result.lastTx.status == TxStatus::Timeout) ++result.timedOut;
                    else ++result.failed;
                    failure_ = std::string("CAN TX ") + TxStatusName(result.lastTx.status) +
                        " at SBL frame " + std::to_string(result.frames) + "; not ACK-confirmed";
                    return false;
                }
                ++result.acked;
            }

            const auto match = Wait(sent + streamTimeoutUs);
            if (match == Match::Echo) {
                ++result.echoed;
                continue;
            }
            if (match == Match::Reset) {
                streamReset_ = true;
                failure_ = "BAM password echo CAN 0x001 detected during SBL stream; ECU is in BAM";
            } else if (match == Match::Mismatch) {
                failure_ = "SBL echo mismatch at frame " + std::to_string(result.frames) +
                    "; " + std::to_string(result.echoed) + " frames verified";
            } else {
                char location[160];
                std::snprintf(location, sizeof(location),
                    "SBL echo timeout at frame %lu, RAM address 0x%08lX; %lu frames verified (expected CAN 0x031)",
                    (unsigned long)result.frames, (unsigned long)(kernelAddress - bridgeBytes + offset),
                    (unsigned long)result.echoed);
                failure_ = location;
            }
            return false;
        }
        return WaitKernelReady();
    } catch (const std::exception &error) {
        receiveMode_ = ReceiveMode::Idle;
        failure_ = error.what();
        return false;
    }
}

ECUService_BAM::BookEResult ECUService_BAM::LoadBookEKernel(std::size_t length, const ReadKernel &readKernel,
                                                          const std::function<bool()> &canReplay) {
    BookEResult result;
    ClearFailure();
    if (!length || length > kernelCapacity || !readKernel || !canReplay || options_.autoBaud ||
        !options_.vle || !options_.deferReady || address_ != sblAddress || size_ != sizeof(E92TinySbl)) {
        failure_ = "Invalid E92 Book E loader or kernel";
        return result;
    }
    for (uint32_t attempt = 1; attempt <= 5; ++attempt) {
        RestartDownload();
        const auto attempts = result;
        result = {};
        result.attempts = attempt;
        result.echoDetections = attempts.echoDetections;
        result.echoAfterFrames = attempts.echoAfterFrames;
        result.totalFrames = attempts.totalFrames;
        SelectBaud(attempt == 1 ? 200000 : 100000);
        if (attempt > 1 && runtime_.discardReceived) runtime_.discardReceived();
        result.sblLoaded = WriteMemory(sblAddress, E92TinySbl, sizeof(E92TinySbl)) == ECU_SERVICE_ERROR_NONE;
        if (result.sblLoaded) {
            result.ready = StreamBookE(length, readKernel, result);
            result.totalFrames += result.frames;
            if (streamReset_) {
                ++result.echoDetections;
                result.echoAfterFrames = result.frames;
            }
        }
        if (result.ready) break;
        const bool replay = canReplay();
        result.restartUpload = !replay && streamReset_;
        if (!replay || !(streamReset_ || (!result.sblLoaded && (attempt == 1 || echoFailed_)))) break;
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
    if (state_ == State::Loaded) {
        state_ = State::Failed;
        if (!options_.deferReady && !WaitKernelReady()) return ECU_SERVICE_ERROR_TIMEOUT;
        state_ = State::Loaded;
    }
    return ECU_SERVICE_ERROR_NONE;
}
ECUServiceErrorCode ECUService_BAM::ExecuteMemory(uint32_t address) {
    if (state_ != State::Loaded || address != address_) return ECU_SERVICE_ERROR_BAD_RESPONSE;
    state_ = State::Failed;
    return ECU_SERVICE_ERROR_NONE;
}
