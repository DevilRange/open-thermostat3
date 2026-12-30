#pragma once

#include <cstdint>
#include <optional>

#include "ot3/burner_report.h"
#include "ot3/mqtt_announcement.h"
#include "ot3/mqtt_live.h"
#include "ot3/mqtt_text.h"
#include "ot3/mqtt_topics.h"
#include "ot3/settings.h"

/// What Home Assistant learns of burner protection (docs/features/F05-burner-protection.md, "Home Assistant"): an
/// object in the state message and two sensors, all of it only while the protection is on.
namespace ot3::mqtt {

/// The setting `burnerProt`, not the report: that one says nothing yet right after a start, and the sensors must not
/// be removed then.
[[nodiscard]] bool tells_burner_protection(const settings::Settings& settings);

/// Turns the times of the report into those of the clock. A time that moves by at most 30 s stays as it was told, so
/// that Home Assistant does not store a new one with every message.
class BurnerClock {
public:
    /// `unix_s`: the time now; nothing while the clock is not set.
    BurnerTimes tell(const control::BurnerReport& report, const std::optional<std::int64_t>& unix_s);

private:
    BurnerTimes told_;
};

/// Adds the object to the state message. What does not apply is left out, except for the two times of a pause,
/// which are null.
void write_burner_protection(JsonWriter& json, const control::BurnerReport& report, const BurnerTimes& times);

/// The state is the phase, everything else of the object an attribute.
void write_burner_phase(Announcement& out, const Topics& topics, std::uint32_t expire_after_s);
/// When the pause ends at the latest.
void write_burner_end(Announcement& out, const Topics& topics, std::uint32_t expire_after_s);

inline constexpr std::string_view kBurnerPhaseObject = "burnerProt";
inline constexpr std::string_view kBurnerEndObject = "burnerProtEnd";

}  // namespace ot3::mqtt
