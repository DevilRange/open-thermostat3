#pragma once

#include "ot3/network/unit.h"
#include "ot3/weather_client.h"
#include "ot3/weather_transfer.h"

namespace ot3::network {

/// Sends a request beside the main loop.
class WeatherSender {
public:
    WeatherSender(const WeatherSender&) = delete;
    WeatherSender(WeatherSender&&) = delete;
    WeatherSender& operator=(const WeatherSender&) = delete;
    WeatherSender& operator=(WeatherSender&&) = delete;

    /// Until has_ended() the transfer, which has begun, belongs to the sender.
    virtual void send(weather::Transfer& transfer) = 0;
    /// The one that is under way is of no use any more. It still has to end.
    virtual void cancel() = 0;
    /// The transfer is finished and belongs to the main loop again.
    [[nodiscard]] virtual bool has_ended() const = 0;

protected:
    WeatherSender() = default;
    ~WeatherSender() = default;
};

/// Outside temperature from a weather service (spec 05b, section 8; decision 64). Belongs to the main loop, which never
/// waits for an answer. Large, because the answer is in it.
class WeatherPart {
public:
    WeatherPart(Unit& unit, WeatherSender& sender) : unit_(unit), sender_(sender) {}
    WeatherPart(const WeatherPart&) = delete;
    WeatherPart(WeatherPart&&) = delete;
    WeatherPart& operator=(const WeatherPart&) = delete;
    WeatherPart& operator=(WeatherPart&&) = delete;
    ~WeatherPart() = default;

    /// In every pass. During an update of either chip nothing is asked, and a request under way is ended.
    void pass(bool has_network);

private:
    void work(MainLoop& main, bool may_ask);

    Unit& unit_;
    WeatherSender& sender_;
    weather::Client client_;
    weather::Transfer transfer_;
    bool is_sending_ = false;
};

}  // namespace ot3::network
