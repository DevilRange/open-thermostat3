#include <algorithm>
#include <array>

#include "ot3/hold.h"
#include "ot3/json_reader.h"
#include "ot3/json_text.h"
#include "routes.h"

namespace ot3::network {

namespace {

struct ActionName {
    std::string_view name;
    HybridAction action{};
};
constexpr auto kActions = std::to_array<ActionName>({
    {"calibrate", HybridAction::Calibrate},
    {"cancel", HybridAction::Cancel},
    {"reset", HybridAction::ForgetLearned},
    {"legionella", HybridAction::HeatWater},
});

}  // namespace

Answer hold(const Job& job) {
    const schedule::SentHold sent = schedule::read_hold_request(job.request->body, job.fixes->schedule);
    const bool is_readable = sent.refusal == settings::Refusal::None;
    return answer_to(job, is_readable ? job.main->hold(sent.request) : sent.refusal);
}

Answer act_on_hybrid(const Job& job) {
    const JsonBody body = body_of(job, JsonReading::SlipsAllowed);
    if (const std::optional<Answer> refusal = refuse_broken(job, body)) {
        return *refusal;
    }
    const JsonValue wanted = find_member(body, "action");
    if (wanted.type != JsonValue::Type::Text) {
        return refused(*job.fixes, "Error: missing action");
    }
    const auto* const known = std::ranges::find_if(
        kActions, [&wanted](const ActionName& action) { return text_equals(wanted.raw, action.name); });
    if (known == kActions.end()) {
        return refused(*job.fixes, "Error: unknown action");
    }
    if (!job.main->act_on_hybrid(known->action)) {
        const bool calibrates = known->action == HybridAction::Calibrate;
        return refused(*job.fixes, calibrates ? "Error: calibration cannot start now" : "Error: not possible now");
    }
    return {};
}

Answer start_scan(const Job& job) {
    if (job.main->start_bluetooth_scan()) {
        return {};
    }
    return refused(*job.fixes,
                   job.readings->bluetooth_scan.running ? "already in scan mode" : "Bluetooth does not work");
}

}  // namespace ot3::network
