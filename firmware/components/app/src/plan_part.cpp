#include "plan_part.h"

#include <esp_log.h>

#include "ot3/settings_deviations.h"
#include "time_service.h"

namespace ot3::app {
namespace {

constexpr const char* kTag = "plan";

}  // namespace

void PlanPart::start() {
    if (!storage_.open("ot-hold")) {
        ESP_LOGW(kTag, "the storage for holds cannot be opened: a hold lasts until the next restart");
    }
    plan_.emplace(settings_, schedule::PlanStorage(storage_, stored_), schedule::ScheduleDeviations{});
    if (plan_->hold().is_previous_unusable()) {
        ESP_LOGE(kTag, "revert has a stored value that cannot be used");
    }
}

void PlanPart::pass(const schedule::Surroundings& surroundings) {
    if (plan_) {
        plan_->pass(settings_, surroundings);
    }
}

std::bitset<settings::kCount> PlanPart::not_stored() const {
    constexpr settings::SettingsDeviations kFixes;
    if (!kFixes.failed_saves_told) {
        return {};
    }
    std::bitset<settings::kCount> refused = settings_.not_stored();
    if (plan_ && !plan_->hold().is_stored()) {
        refused.set(settings::index_of(settings::Id::RoomSp));
    }
    return refused;
}

settings::Refusal PlanPart::request(const schedule::HoldRequest& wanted) {
    return plan_ ? plan_->request(wanted, settings_, TimeService::unix_time_s()) : settings::Refusal::NoHold;
}

void PlanPart::set_setpoint(float value_c) {
    if (plan_) {
        plan_->set_setpoint(value_c, settings_, TimeService::unix_time_s());
    }
}

void PlanPart::forget_learned_rate() {
    if (plan_) {
        plan_->forget_learned_rate(settings_);
    }
}

const schedule::NextPoint& PlanPart::next_point() {
    constexpr std::uint32_t kPerMinute = 60;
    const std::uint32_t now_s = TimeService::unix_time_s();
    const Moment moment{.minute = now_s / kPerMinute, .revision = settings_.revision()};
    if (plan_ && next_point_of_ != moment) {
        next_point_ = plan_->next_point(settings_, now_s);
        next_point_of_ = moment;
    }
    return next_point_;
}

}  // namespace ot3::app
