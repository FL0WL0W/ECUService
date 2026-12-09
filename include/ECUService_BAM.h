#pragma once
#include "IECUService.h"
#include "ICANService.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

// Calls and CAN receive delivery must be serialized. The CAN service must
// outlive this loader and its receive callback.
class ECUService_BAM : public IECUService {
public:
    struct Options {
        uint32_t echoTimeoutMs = 20;
        uint8_t busNumber = 0;
        bool vle = false;
    };
    struct BookEResult {
        bool sblLoaded = false, complete = false, restartUpload = false;
        uint32_t frames = 0, echoed = 0;
    };
    using Delay = std::function<void(uint32_t)>;
    using ReadKernel = std::function<void(std::size_t, uint8_t *, std::size_t)>;

    ECUService_BAM(EmbeddedIOServices::ICANService &can, Delay delay, Options options,
                   std::array<uint8_t, 8> password, uint32_t address, uint32_t size);
    ~ECUService_BAM() override;
    ECUService_BAM(const ECUService_BAM &) = delete;
    ECUService_BAM &operator=(const ECUService_BAM &) = delete;

    BookEResult LoadBookEKernel(std::size_t length, const ReadKernel &readKernel);
    bool DownloadComplete() const { return state_ == State::Loaded; }
    const std::string &Failure() const { return failure_; }
    void ClearFailure() { failure_.clear(); }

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
    enum class ReceiveMode { Idle, Echo, StreamEcho };
    enum class Match { None, Echo, Mismatch, Reset };
    void Receive(uint32_t id, const EmbeddedIOServices::CANData_t &data, uint8_t length);
    Match Wait(uint32_t timeoutMs);
    bool StreamBookE(std::size_t length, const ReadKernel &readKernel, BookEResult &result);
    ECUServiceErrorCode exchange(uint32_t tx, uint32_t rx, const uint8_t *data, std::size_t length);

    EmbeddedIOServices::ICANService &can_;
    Delay delay_;
    Options options_;
    std::array<uint8_t, 8> password_;
    uint32_t address_, size_, offset_ = 0, echoedBytes_ = 0;
    EmbeddedIOServices::can_receive_callback_id_t receiveCallback_;
    ReceiveMode receiveMode_ = ReceiveMode::Idle;
    Match match_ = Match::None;
    uint32_t expectedId_ = 0;
    uint8_t expectedLength_ = 0;
    EmbeddedIOServices::CANData_t expectedData_{};
    std::string failure_;
};
