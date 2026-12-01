#pragma once

#include <gtest/gtest.h>
#include "ICommunicationService.h"
#include <vector>
#include <functional>

class TestCommunicationService : public EmbeddedIOServices::ICommunicationService
{
public:
    bool ready = true;
    std::size_t consumed = 0;
    std::vector<std::vector<uint8_t>> sent;
    std::function<void(const std::vector<uint8_t>&)> onSend;
    std::function<void(uint32_t)> onDelay;
    uint32_t elapsed = 0;

    bool Ready() override { return ready; }
    void Send(const void *data, size_t length) override
    {
        const auto *bytes = static_cast<const uint8_t*>(data);
        sent.emplace_back(bytes, bytes + length);
        const auto request = sent.back();
        if(onSend) onSend(request);
    }
    void Reply(const std::vector<uint8_t> &data)
    {
        consumed = Receive(data.data(), data.size());
    }
    void Delay(uint32_t milliseconds)
    {
        elapsed += milliseconds;
        ASSERT_LT(elapsed, 100000U); // Turn a broken timeout into a test failure.
        if(onDelay) onDelay(milliseconds);
    }
    std::size_t CallbackCount() const { return _receiveCallBackMap.size(); }
};
