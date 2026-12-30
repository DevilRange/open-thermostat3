#include "ot3/settings_watch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace ot3::settings {

namespace {

constexpr float kDesignFlowMovedK = 0.01F;  // spec 03a, 4.3

constexpr std::array kMqttAccess = {Id::MqttIp, Id::MqttPort, Id::MqttUseTls, Id::MqttUser, Id::MqttPass};
constexpr std::array kTimeService = {Id::SntpSrv1, Id::SntpSrv2, Id::SntpSrv3, Id::Tz};

bool any_changed(const Settings& settings, std::span<const Id> ids, std::uint32_t revision) {
    return std::ranges::any_of(ids, [&](Id id) { return settings.changed_since(id, revision); });
}

}  // namespace

Watch::Watch(const Settings& settings)
    : seen_revision_(settings.revision()), learned_at_design_flow_c_(settings.get<Id::FlowAtDesign>()) {}

Notice Watch::pass(Settings& settings, bool learned_curve_given) {
    if (settings.revision() == seen_revision_) {
        return {};
    }
    const float design_flow_c = settings.get<Id::FlowAtDesign>();
    if (learned_curve_given) {
        learned_at_design_flow_c_ = design_flow_c;
    }
    const Notice notice{
        .any = true,
        .mqtt_access = any_changed(settings, kMqttAccess, seen_revision_),
        .mqtt_topics = settings.changed_since(Id::MqttIdTopics, seen_revision_),
        .time_service = any_changed(settings, kTimeService, seen_revision_),
        .design_flow = std::fabs(design_flow_c - learned_at_design_flow_c_) > kDesignFlowMovedK,
    };
    seen_revision_ = settings.revision();
    if (notice.design_flow) {
        learned_at_design_flow_c_ = design_flow_c;
        settings.set<Id::LearnFad>(0.0F);
    }
    return notice;
}

}  // namespace ot3::settings
