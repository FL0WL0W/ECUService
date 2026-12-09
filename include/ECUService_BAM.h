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
    enum class TxStatus { NotSent, Acked, Failed, Timeout, BusOff };
    struct TxResult {
        TxStatus status = TxStatus::NotSent;
        uint32_t txErrors = 0, rxErrors = 0, busErrors = 0;
    };
    struct Runtime {
        std::function<int64_t()> nowUs;
        std::function<void()> poll; // Pump one receive opportunity, including a bounded wait if idle.
        std::function<void(uint32_t)> delayUs;
        std::function<void(uint32_t)> selectBaud;
        std::function<void()> discardReceived;
        std::function<std::string()> busStatus;
        // Optional. A Send with a completion callback requests a confirmed
        // send. If supported, the adapter exposes its result when Send returns.
        std::function<TxResult()> lastTransmit;
    };
    struct Options {
        uint32_t baudRate = 200000;
        uint32_t readyId = 0x7E8;
        uint32_t echoTimeoutUs = 20000;
        uint32_t passwordDelayUs = 0;
        uint8_t busNumber = 0;
        bool autoBaud = false;
        bool vle = false;
        bool deferReady = false;
    };
    struct BookEResult {
        bool ready = false, sblLoaded = false, restartUpload = false;
        uint32_t attempts = 0, echoDetections = 0, echoAfterFrames = 0, totalFrames = 0;
        uint32_t frames = 0, echoed = 0, maxGapUs = 0;
        uint32_t acked = 0, failed = 0, timedOut = 0;
        TxResult lastTx;
    };
    using ReadKernel = std::function<void(std::size_t, uint8_t *, std::size_t)>;

    ECUService_BAM(EmbeddedIOServices::ICANService &can, Runtime runtime, Options options,
                   std::array<uint8_t, 8> password, uint32_t address, uint32_t size);
    ~ECUService_BAM() override;
    ECUService_BAM(const ECUService_BAM &) = delete;
    ECUService_BAM &operator=(const ECUService_BAM &) = delete;

    // Replay requires a source that can start reading again at offset zero.
    BookEResult LoadBookEKernel(std::size_t length, const ReadKernel &readKernel,
                               const std::function<bool()> &canReplay);
    const std::string &Failure() const { return failure_; }
    void ClearFailure() { failure_.clear(); }
    static const char *TxStatusName(TxStatus status);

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
    enum class ReceiveMode { Idle, Echo, StreamEcho, Ready };
    enum class Match { None, Echo, Mismatch, Reset };
    void RestartDownload();
    void Receive(uint32_t id, const EmbeddedIOServices::CANData_t &data, uint8_t length);
    Match Wait(int64_t deadline);
    void SelectBaud(uint32_t rate);
    bool Synchronize();
    bool WaitKernelReady();
    bool StreamBookE(std::size_t length, const ReadKernel &readKernel, BookEResult &result);
    ECUServiceErrorCode exchange(uint32_t tx, uint32_t rx, const uint8_t *data, std::size_t length);

    EmbeddedIOServices::ICANService &can_;
    Runtime runtime_;
    Options options_;
    std::array<uint8_t, 8> password_;
    uint32_t address_, size_, offset_ = 0, baud_, echoedBytes_ = 0;
    EmbeddedIOServices::can_receive_callback_id_t receiveCallback_;
    ReceiveMode receiveMode_ = ReceiveMode::Idle;
    Match match_ = Match::None;
    uint32_t expectedId_ = 0;
    uint8_t expectedLength_ = 0;
    EmbeddedIOServices::CANData_t expectedData_{};
    bool echoFailed_ = false, streamReset_ = false;
    std::string failure_;
};
