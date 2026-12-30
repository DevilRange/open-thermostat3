// The retained message "iterm": any text at any time, together with any content of the RTC memory.
#include <fuzzer/FuzzedDataProvider.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

#include "accepted.h"
#include "fuzz_check.h"
#include "original_behaviour.h"
#include "ot3/integral_store.h"

namespace {

using namespace ot3::control;
using ot3::test::Accepted;
using ot3::test::require;

Accepted message_taken("message with an integral taken");
Accepted integral_restored("integral restored");

void check_restored(const RestoredIntegral& restored, const IntegralUse& use) {
    const bool for_hybrid = use.selected == Algorithm::Hybrid;
    require((restored.owner == IntegralOwner::HybridTrim) == for_hybrid);
    if (for_hybrid) {
        require(restored.value >= -15.0F && restored.value <= 15.0F);
    } else {
        require(restored.value >= 10.0F && restored.value <= static_cast<float>(use.cap_c));
    }
}

/// What we send we can read again.
void check_round_trip(float value, std::uint32_t unix_time_s) {
    const IntegralText text = integral_text(value, unix_time_s);
    const auto read = parse_integral(text.view());
    if (read) {
        require(std::fabs(*read - value) <= 0.0001F + (std::fabs(value) * 1e-6F));
        constexpr std::uint32_t kClockSetAfterS =
            1'735'689'600;  // before that the clock is not set and no time is sent
        require(parse_unix_time(text.view()) == (unix_time_s > kClockSetAfterS ? unix_time_s : 0));
    } else {
        require(!(std::fabs(value) <= 999'999.0F));
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    FuzzedDataProvider input(data, size);
    const bool repaired = input.ConsumeBool();
    std::uint32_t now_ms = input.ConsumeIntegral<std::uint32_t>();
    IntegralStore store(repaired ? ot3::Deviations{} : ot3::test::as_the_original(), now_ms);
    int restored_count = 0;
    while (input.remaining_bytes() > 0) {
        const IntegralUse use{
            .selected = static_cast<Algorithm>(input.ConsumeIntegralInRange<int>(0, 4)),
            .cap_c = input.ConsumeIntegralInRange<std::uint8_t>(11, 100),
        };
        now_ms += input.ConsumeIntegral<std::uint32_t>() >> input.ConsumeIntegralInRange<unsigned>(0, 31);
        if (input.ConsumeBool()) {
            const auto result = store.take_message(now_ms, input.ConsumeRandomLengthString(40), use);
            message_taken.count_if(result == IntegralStore::MessageResult::Accepted);
        }
        const IntegralMoment moment{
            .now_ms = now_ms, .unix_time_s = input.ConsumeIntegral<std::uint32_t>(), .network = input.ConsumeBool()};
        const auto restored = store.restore(moment, input.ConsumeFloatingPoint<float>(), use);
        integral_restored.count_if(restored.has_value());
        if (restored) {
            ++restored_count;
            if (repaired) {
                check_restored(*restored, use);
            }
        }
        const float present = input.ConsumeFloatingPoint<float>();
        const IntegralStore::SaveOrder order = store.save(moment, present);
        require(moment.network || !order.publish);
        require(moment.network || repaired || !order.write_rtc);
        check_round_trip(present, moment.unix_time_s);
    }
    require(!repaired || restored_count <= 1);
    return 0;
}
