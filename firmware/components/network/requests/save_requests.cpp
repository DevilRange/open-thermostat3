#include <initializer_list>

#include "compose.h"
#include "ot3/json_reader.h"
#include "ot3/not_taken.h"
#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "own_settings.h"
#include "routes.h"
#include "short_text.h"

namespace ot3::network {

using settings::Refusal;

namespace {

/// "OK" only if nothing was left out (decision 53). `integral_works`: false if the application could not set it.
Answer answer_to(const Job& job, const settings::NotTaken& not_taken, bool integral_works = true) {
    if (not_taken.names().empty() && integral_works) {
        return {};
    }
    std::size_t length = 0;
    const auto add = [&](std::initializer_list<std::string_view> pieces) {
        length += compose(job.buffer.subspan(length), pieces).size();
    };
    std::string_view before = "Not taken: ";
    if (!integral_works) {
        add({before, "pidIntegral"});
        before = ", ";
    }
    for (const char* const name : not_taken.names()) {
        add({before, name});
        before = ", ";
    }
    if (not_taken.others() > 0) {
        add({" and ", number_text(static_cast<std::uint32_t>(not_taken.others())).view(), " more"});
    }
    add({". Everything else in the request is saved"});
    return refused(*job.fixes, {job.buffer.data(), length});
}

}  // namespace

JsonBody body_of(const Job& job, JsonReading allowed) {
    return {job.request->body, settings::reading_with(allowed, job.fixes->settings)};
}

std::optional<Answer> refuse_broken(const Job& job, const JsonBody& body) {
    const std::optional<std::size_t> place = json_break(body);
    if (!place.has_value() || !job.fixes->settings.broken_json_refused) {
        return std::nullopt;
    }
    const NumberText byte = number_text(static_cast<std::uint32_t>(*place));
    return refused(*job.fixes, compose(job.buffer, {
                                                       "The body is not complete JSON (byte ",
                                                       byte.view(),
                                                       "); nothing was changed",
                                                   }));
}

Answer answer_to(const Job& job, settings::Refusal refusal, JsonReading allowed) {
    if (refusal == Refusal::None) {
        return {};
    }
    return refuse_broken(job, body_of(job, allowed)).value_or(refused(*job.fixes, settings::text_of(refusal)));
}

Answer refused(const WebDeviations& fixes, std::string_view text) {
    return {.status = fixes.request_errors_are_400 ? kBadRequest : kServerError, .text = text};
}

Answer save_config(const Job& job) {
    settings::Settings& settings = job.main->settings();
    const OwnSettingsBefore before(settings);
    settings::ConfigOutcome outcome = settings::save_config(settings, job.request->body, job.fixes->settings);
    if (outcome.refusal != Refusal::None) {
        return answer_to(job, outcome.refusal, JsonReading::MissingValuesAllowed);
    }
    if (!job.readings->own_settings.can_be_stored) {
        note_lost(before.put_back(settings), outcome.not_taken);
    }
    if (outcome.new_password.has_value() && !job.new_password.empty() &&
        !settings::store_password_hash(settings, outcome, job.new_password)) {
        return answer_to(job, Refusal::NoRoom);
    }
    const bool integral_works = !outcome.integral.has_value() || job.main->set_integral(*outcome.integral);
    return answer_to(job, outcome.not_taken, integral_works);
}

Answer save_sensor_config(const Job& job) {
    return answer_to(job, settings::save_sensor_config(job.main->settings(), job.request->body, job.fixes->settings));
}

Answer save_schedule(const Job& job) {
    const settings::ScheduleOutcome outcome =
        settings::save_schedule(job.main->settings(), job.request->body, job.fixes->settings);
    return outcome.refusal == Refusal::None ? answer_to(job, outcome.not_taken) : answer_to(job, outcome.refusal);
}

Answer save_member_id(const Job& job) {
    return answer_to(job, settings::save_member_id(job.main->settings(), job.request->body, job.fixes->settings));
}

Answer save_max_modulation(const Job& job) {
    return answer_to(job, settings::save_max_modulation(job.main->settings(), job.request->body, job.fixes->settings));
}

}  // namespace ot3::network
