// 01-integral.json: what happens to the integral over a restart, with every deviation off.
#include <algorithm>
#include <cstdint>
#include <string>

#include "control_vectors.h"
#include "original_behaviour.h"
#include "ot3/integral_store.h"
#include "ot3/pid.h"

namespace {

using namespace ot3::control;
using ot3::json::Value;
using ot3::test::as_the_original;
using ot3::test::Comparison;
using ot3::test::float_of;
using ot3::test::load_vectors;

/// "44.5;AGO12H" of the vectors with the time filled in.
std::string message_from(const std::string& text, std::uint32_t unix_time_s) {
    constexpr std::uint32_t kTwelveHoursS = 43'200;
    const std::size_t separator = text.find(';');
    const std::string sent = separator == std::string::npos ? "" : text.substr(separator + 1);
    const std::string value = text.substr(0, separator);
    if (sent == "NOW") {
        return value + ";" + std::to_string(unix_time_s);
    }
    if (sent == "AGO12H") {
        return value + ";" + std::to_string(unix_time_s - kTwelveHoursS);
    }
    if (sent == "AGO12H1") {
        return value + ";" + std::to_string(unix_time_s - kTwelveHoursS - 1);
    }
    return text;
}

struct Device {
    explicit Device(const Value& sequence)
        : unix_time_s(sequence["clock_at_start"].integer<std::uint32_t>()), rtc(float_of(sequence["rtc_at_start"])) {}

    void pass(const Value& events, Comparison& comparison, const Value& expected_message) {
        const Value* dt = events.find("dt");
        const std::uint32_t step_ms = dt != nullptr ? dt->integer<std::uint32_t>() : 250;
        now_ms += step_ms;
        total_ms += step_ms;
        if (const Value* clock = events.find("clock")) {
            unix_time_s += clock->integer<std::uint32_t>();
        }
        if (const Value* integral = events.find("pid")) {
            pid.set_integral(float_of(*integral));
        }
        const IntegralUse use{.selected = Algorithm::Pid, .cap_c = 80};
        if (const Value* message = events.find("message")) {
            (void)store.take_message(now_ms, message_from(message->text(), unix_time_s), use);
        }
        const IntegralMoment moment{.now_ms = now_ms, .unix_time_s = unix_time_s, .network = true};
        if (const auto restored = store.restore(moment, rtc, use); restored && restored->owner == IntegralOwner::Pid) {
            pid.set_integral(restored->value);
        }
        const auto order = store.save(moment, pid.integral());
        if (order.write_rtc) {
            rtc = pid.integral();
        }
        const std::string published =
            order.publish ? std::string(integral_text(pid.integral(), unix_time_s).view()) : "nothing";
        comparison.same("published", expected_message.is_null() ? "nothing" : expected_message.text(), published);
    }

    std::uint32_t now_ms = 5000;
    std::uint64_t total_ms = 5000;  // the vectors do not wrap the clock
    std::uint32_t unix_time_s;
    float rtc;
    Pid pid;
    IntegralStore store{as_the_original(), 5000};
};

TEST_CASE("01-integral.json: storage") {
    const Value vectors = load_vectors("01-integral.json");
    Comparison comparison;
    for (const Value& sequence : vectors["storage"]["sequences"].items()) {
        Device device(sequence);
        std::size_t row = 0;
        for (const Value& entry : sequence["passes"].items()) {
            comparison.at(sequence["name"].text(), row++);
            device.pass(entry[0], comparison, entry[4]);
            comparison.same("clock", entry[1], device.total_ms);
            comparison.same("PID integral", entry[2], device.pid.integral());
            comparison.same("RTC memory", entry[3], device.rtc);
        }
    }
    comparison.finish(700);
}

TEST_CASE("01-integral.json: routing") {
    constexpr float kTrimLimit = 8.0F;
    const Value vectors = load_vectors("01-integral.json");
    Comparison comparison;
    std::size_t row = 0;
    for (const Value& entry : vectors["routing"]["rows"].items()) {
        comparison.at("routing", row++);
        const float value = float_of(entry[1]);
        Pid pid;
        float trim = 0.0F;
        if (owner_by_size(value) == IntegralOwner::Pid) {
            pid.set_integral(value);
        } else {
            trim = std::clamp(value, -kTrimLimit, kTrimLimit);
        }
        comparison.same("PID integral", entry[2], pid.integral());
        comparison.same("trim", entry[3], trim);
        const auto algorithm = static_cast<Algorithm>(entry[0].integer<int>());
        comparison.same("stored value", entry[4], integral_to_store(algorithm, pid.integral(), trim));
    }
    comparison.finish(171);
}

}  // namespace
