#include "time_service.h"

#include <esp_err.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_sntp.h>

#include <cstdlib>
#include <ctime>

namespace ot3::app {
namespace {

constexpr std::array<const char*, TimeSettings::kServers> kDefaultServers{
    "pool.ntp.org",
    "time.nist.gov",
    "time.google.com",
};

std::tm local_time(std::time_t seconds) {
    std::tm local{};
    localtime_r(&seconds, &local);
    return local;
}

/// The clock starts in 1970.
bool is_valid(const std::tm& local) {
    constexpr int kYearsBefore = 1900;
    constexpr int kFirstPossibleYear = 2017;
    return local.tm_year + kYearsBefore >= kFirstPossibleYear;
}

}  // namespace

void TimeService::start(const TimeSettings& settings) {
    settings_ = settings;
    apply_zone();
}

void TimeService::connect() {
    const esp_err_t result = esp_netif_init();  // the client needs the task of the network library
    has_network_ = result == ESP_OK;
    if (has_network_) {
        start_client();
    } else {  // no reason to stop the heating (docs/design-decisions.md, 44)
        ESP_LOGE("time", "network library: %s", esp_err_to_name(result));
    }
}

void TimeService::change(const TimeSettings& settings) {
    if (settings == settings_) {
        return;
    }
    if (has_network_) {
        esp_sntp_stop();
    }
    settings_ = settings;
    apply_zone();
    if (has_network_) {
        start_client();
    }
}

void TimeService::apply_zone() const {
    // NOLINTNEXTLINE(concurrency-mt-unsafe): only the main task changes the environment
    setenv("TZ", settings_.zone.data(), 1);
    tzset();
}

void TimeService::start_client() {
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_servermode_dhcp(true);
    std::size_t place = 0;
    for (const TimeSettings::Text& chosen : settings_.servers) {
        const char* name = chosen.front() != '\0' ? chosen.data() : kDefaultServers.at(place);
        ++place;
        esp_sntp_setservername(static_cast<unsigned char>(place), name);  // 0 stays free for the router's server
    }
    esp_sntp_init();
}

control::LocalTime TimeService::now() {
    const std::tm local = local_time(std::time(nullptr));
    return {
        .valid = is_valid(local),
        .weekday = static_cast<std::uint8_t>(local.tm_wday),
        .hour = static_cast<std::uint8_t>(local.tm_hour),
        .day_of_year = static_cast<std::uint16_t>(local.tm_yday),
    };
}

std::uint32_t TimeService::unix_time_s() {
    return static_cast<std::uint32_t>(std::time(nullptr));
}

std::string_view TimeService::text(std::array<char, kTextSize>& buffer) {
    return text(buffer, std::time(nullptr));
}

std::string_view TimeService::text(std::array<char, kTextSize>& buffer, std::int64_t unix_s) {
    const std::tm local = local_time(static_cast<std::time_t>(unix_s));
    if (!is_valid(local)) {
        return {};
    }
    return {buffer.data(), std::strftime(buffer.data(), buffer.size(), "%Y-%m-%d %H:%M:%S", &local)};
}

}  // namespace ot3::app
