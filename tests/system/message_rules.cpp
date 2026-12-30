// The rules about what the thermostat puts on the line. The boiler acts on these words, not on the state inside.
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <sstream>

#include "boiler.h"
#include "expectation.h"
#include "flow_bounds.h"
#include "ot_word.h"
#include "rules.h"

namespace ot3::sim {

namespace {

constexpr std::int64_t kLongestGapMs = 2200;              // silent STM32: 2100 ms (spec 02, 4.12)
constexpr std::int64_t kFirstWordMs = 5 * kSecondMs;      // after a start
constexpr std::int64_t kLongestRoundMs = 20 * kSecondMs;  // IDs 0 and 1 come in every round of the schedule
constexpr std::int64_t kLinkSettlesMs = 65 * kSecondMs;
/// Without an answer the same word is sent again for 60 s, then the next one (spec 02, 4.5 and 4.12).
constexpr std::int64_t kRepeatsMs = 62 * kSecondMs;
constexpr std::int64_t kWordsPerRound = 5;     // 0, 25, 1, 17 and one slow ID (spec 02, 4.8)
constexpr std::int64_t kWordsAfterStart = 12;  // nine slow IDs, then 0, 25, 1 (spec 02, 4.8)
constexpr std::int64_t kFollowsMs = 3 * kSecondMs;
constexpr std::int64_t kSettingIsSentMs = 5 * kSecondMs;
constexpr double kToleranceC = 0.02;

constexpr std::uint8_t kHeatingBit = 0x01;
constexpr std::uint8_t kHotWaterBit = 0x02;
constexpr std::uint8_t kCoolingBit = 0x04;
constexpr std::uint8_t kSecondCircuitBit = 0x10;
constexpr std::uint8_t kSummerBit = 0x20;
constexpr std::uint8_t kNoMeaningBits = 0xC0;

std::string word_text(std::uint32_t bits) {
    std::ostringstream text;
    text << "word " << std::hex << bits;
    return text.str();
}

/// The setting now or a moment ago, in whole degrees as the messages carry it.
bool is_one_of(double value, std::initializer_list<double> allowed) {
    return std::ranges::any_of(allowed, [value](double one) { return std::floor(one) == value; });
}

}  // namespace

void MessageRules::remember(const Truth& truth, const ThermostatState& state) {
    same_heating_ms_ = same_heating_.update(truth.now_ms, state.heating == heating_ && truth.running_ms > 0);
    heating_ = state.heating;
    if (recent_flow_.empty() || recent_flow_.back().flow_c != state.flow_setpoint_c) {
        recent_flow_.push_back({.at_ms = truth.now_ms, .flow_c = state.flow_setpoint_c});
    }
    // The oldest sample that is kept was still valid at the beginning of the time span.
    while (recent_flow_.size() > 1 && recent_flow_[1].at_ms < truth.now_ms - kFollowsMs - 2 * truth.tick_ms) {
        recent_flow_.pop_front();
    }
    // The word may have been built before the last change, and be repeated if the line fails.
    const std::int64_t old_ms =
        truth.now_ms - kSettingIsSentMs - (truth.link_good_ms > kLinkSettlesMs ? 0 : kRepeatsMs);
    hot_water_setting_.add(truth.now_ms, static_cast<double>(truth.settings.hot_water_setpoint_c));
    hot_water_setting_.forget_before(old_ms);
    user_limit_.add(truth.now_ms, static_cast<double>(truth.settings.ch_max_c));
    user_limit_.forget_before(old_ms);
    target_.add(truth.now_ms, static_cast<double>(truth.settings.room_setpoint_c));
    target_.forget_before(old_ms);
    if (std::isfinite(state.room_c)) {
        room_.add(truth.now_ms, static_cast<double>(state.room_c));
        room_.forget_before(old_ms);
    }
    const UserSettings& settings = truth.settings;
    const bool decides = settings.mode == HeatingMode::Heat && settings.algorithm != Algorithm::Hybrid &&
                         !state.room_failed && !state.link_lost && truth.running_ms > 0;
    room_decides_ms_ = room_decides_.update(truth.now_ms, decides);
}

bool MessageRules::was_flow_lately(double flow_c) const {
    const auto [lowest, highest] = std::ranges::minmax_element(recent_flow_, {}, &FlowSample::flow_c);
    return flow_c >= static_cast<double>(lowest->flow_c) - kToleranceC &&
           flow_c <= static_cast<double>(highest->flow_c) + kToleranceC;
}

/// A word without a good answer is sent again for 60 s, with its old content (spec 02, 4.5, step 3, and 4.12). So only
/// a word that directly follows the same word can be a repeat: the schedule never takes an ID twice in a row.
bool MessageRules::may_be_repeated(const Truth& truth, std::uint32_t bits) const {
    constexpr std::int64_t kNoAnswerMs = 900;  // on a good line the last answer is 500 ms old when a word goes out
    const bool noisy = truth.knobs->is_on(Knob::Line);
    const bool no_answer = noisy || truth.link_silent_ms > kNoAnswerMs + truth.tick_ms / 2;
    return no_answer && bits == last_word_ && truth.now_ms - first_sent_ms_ < kRepeatsMs + 2 * truth.tick_ms;
}

/// IDs 0 and 1 come in every round. If the boiler does not answer, each word of the round takes 60 s.
std::int64_t MessageRules::longest_round_ms(const Truth& truth) const {
    if (std::min(truth.running_ms, truth.link_good_ms) - kLinkSettlesMs > kLongestRoundMs) {
        return kLongestRoundMs + 10 * truth.tick_ms;
    }
    if (!status_sent_ || !setpoint_sent_) {  // the schedule is still in its first words
        return kWordsAfterStart * kRepeatsMs;
    }
    const std::int64_t fault_word = truth.knobs->is_on(Knob::BoilerFault) ? 1 : 0;  // ID 5 then has its own turn
    return (kWordsPerRound + fault_word) * kRepeatsMs + 10 * truth.tick_ms;
}

void MessageRules::check_gaps(const Truth& truth, std::vector<Finding>& findings) const {
    // The answers wait while a pass of the main loop takes long, so the next word waits, too.
    const std::int64_t word_gap_ms = truth.now_ms - last_word_ms_ - busy_ms_;
    if (truth.running_ms > kFirstWordMs && word_gap_ms > kLongestGapMs + 3 * truth.tick_ms) {
        findings.push_back({Rule::MessagesFlow, "no word for " + std::to_string(word_gap_ms) + " ms"});
    }
    const std::int64_t round_gap_ms = truth.now_ms - std::min(last_status_ms_, last_setpoint_ms_);
    if (round_gap_ms > longest_round_ms(truth)) {
        findings.push_back({Rule::MessagesFlow, "ID 0 or ID 1 missing for " + std::to_string(round_gap_ms) + " ms"});
    }
}

void MessageRules::check_status(const Truth& truth, const Word& word, std::vector<Finding>& findings) const {
    const std::uint8_t bits = word.high();
    if (same_heating_ms_ > kFollowsMs && ((bits & kHeatingBit) != 0) != heating_) {
        findings.push_back({Rule::MessagesTellTheState, "heating bit differs from the state"});
    }
    const bool settled = std::min(truth.settings_age_ms, truth.running_ms) > kSettingIsSentMs;
    if (settled && ((bits & kHotWaterBit) != 0) != truth.settings.hot_water) {
        findings.push_back({Rule::HotWaterAsWanted, "hot water enabled differs from the setting"});
    }
    if ((bits & (kCoolingBit | kSecondCircuitBit | kNoMeaningBits)) != 0) {  // the simulated boiler cannot cool
        findings.push_back({Rule::HotWaterAsWanted, "ID 0 asks for cooling or for a second heating circuit"});
    }
    check_summer(truth, bits, findings);
}

/// Summer mode means: no heating is wanted at all (spec 02, 4.6, bit 5). Only Hybrid has a heating limit of its own.
void MessageRules::check_summer(const Truth& truth, std::uint8_t bits, std::vector<Finding>& findings) const {
    const bool is_summer = (bits & kSummerBit) != 0;
    const bool settled = std::min({room_decides_ms_, truth.settings_age_ms, truth.link_good_ms}) > kSettingIsSentMs;
    if (is_summer && (settled || (bits & kHeatingBit) != 0)) {
        findings.push_back({Rule::MessagesTellTheState, "ID 0 says summer mode although heating is enabled"});
    }
}

/// IDs 16 and 24: only for the display of the boiler, or for its own control.
void MessageRules::check_told(const Word& word, std::vector<Finding>& findings) const {
    constexpr double kStepK = 0.01;  // of the format, and rounding
    const RecentRange& range = word.id == data_id::kRoomSetpoint ? target_ : room_;
    const double value_c = from_f88(word.data);
    if (range.empty() || value_c < range.lowest() - kStepK || value_c > range.highest() + kStepK) {
        findings.push_back({Rule::MessagesTellTheState, "ID " + std::to_string(word.id) + " tells " +
                                                            std::to_string(value_c) + ", which is not the truth"});
    }
}

/// The curve and Hybrid need the outside sensor of the boiler, so ID 27 has to have its turn (spec 02, 4.8), unless the
/// boiler does not know it.
void MessageRules::check_outside_asked(const Truth& truth, std::vector<Finding>& findings) {
    constexpr int kUnknownId = 3;  // of the knob
    const bool asked = std::ranges::any_of(
        truth.words, [](std::uint32_t bits) { return unpack(bits).id == data_id::kOutsideTemperature; });
    // An ID that the boiler did not know is not asked any more, also not after a restart (spec 02, 4.7).
    const bool unknown =
        truth.knobs->is_on(Knob::BoilerSimple) || truth.knobs->number(Knob::BoilerOutside) == kUnknownId;
    outside_was_unknown_ = outside_was_unknown_ || unknown;
    const bool wanted = counts_boiler_outside(truth.settings) && !outside_was_unknown_ && truth.running_ms > 0;
    const std::int64_t missing_ms = outside_not_asked_.update(truth.now_ms, wanted && !asked);
    if (std::min(missing_ms, truth.link_good_ms) > slow_rounds_ms(truth, 2) + kRepeatsMs) {
        findings.push_back({Rule::MessagesFlow, "ID 27 not asked for " + std::to_string(missing_ms / kSecondMs) +
                                                    " s, but the outside temperature of the boiler is wanted"});
    }
}

/// The user's setpoint or the weekly boost, within the range of the boiler (B146) once ID 48 had its turn.
bool MessageRules::may_be_hot_water_setpoint(const Truth& truth, double value_c) const {
    constexpr double kBoostC = 60.0;
    const std::optional<HotWaterRange> range = hot_water_range(*truth.knobs);
    const double highest_c = hot_water_setting_.highest();
    const double lowest_c = hot_water_setting_.lowest();
    const double boosted_c = truth.settings.legionella_boost ? std::max(highest_c, kBoostC) : highest_c;
    const bool range_is_new = std::min(truth.running_ms, truth.link_good_ms) < slow_rounds_ms(truth, 2);
    return is_one_of(value_c, {within(range, highest_c), within(range, lowest_c), within(range, boosted_c)}) ||
           (range_is_new && is_one_of(value_c, {highest_c, lowest_c, boosted_c}));
}

/// The user's limit. The boiler's own maximum only if the user has none now, or a higher one (B79).
bool MessageRules::may_be_limit(const Truth& truth, double value_c) const {
    constexpr double kNoLimitC = 11.0;
    const double upper_c = (*truth.knobs)[Knob::BoilerUpperC];
    const bool has_none = user_limit_.lowest() < kNoLimitC || user_limit_.highest() > upper_c;
    return is_one_of(value_c, {user_limit_.highest(), user_limit_.lowest()}) ||
           (has_none && is_one_of(value_c, {upper_c}));
}

/// IDs 14, 16, 24, 56 and 57: what the boiler keeps or shows.
void MessageRules::check_setting(const Truth& truth, const Word& word, std::vector<Finding>& findings) const {
    constexpr double kFullModulation = 100.0;
    const auto value = static_cast<double>(word.high());
    const std::string text = "ID " + std::to_string(word.id) + " = " + std::to_string(word.high());
    switch (word.id) {
        case data_id::kMaxModulation:
            if (value != kFullModulation) {
                findings.push_back({Rule::ColdRoomGetsHeat, text + " limits the power of the boiler"});
            }
            return;
        case data_id::kHotWaterSetpoint:
            if (!may_be_hot_water_setpoint(truth, value)) {
                findings.push_back({Rule::HotWaterAsWanted, text + " is not the user's setting"});
            }
            return;
        case data_id::kMaxFlowSetpoint:
            if (!may_be_limit(truth, value)) {
                findings.push_back({Rule::SetpointWithinLimits, text + " is no limit of the user or the boiler"});
            }
            return;
        case data_id::kRoomSetpoint:
        case data_id::kRoomTemperature:
            check_told(word, findings);
            return;
        default:
            return;
    }
}

void MessageRules::check_word(const Truth& truth, std::uint32_t bits, std::vector<Finding>& findings) {
    const Word word = unpack(bits);
    if (!parity_is_even(bits) || (word.type != WordType::ReadData && word.type != WordType::WriteData)) {
        findings.push_back({Rule::MessagesFlow, "no valid request"});
        return;
    }
    const bool repeated = may_be_repeated(truth, bits);
    if (word.id == data_id::kStatus) {
        last_status_ms_ = truth.now_ms;
        status_sent_ = true;
        if (!repeated) {
            check_status(truth, word, findings);
        }
    } else if (word.id == data_id::kFlowSetpoint) {
        last_setpoint_ms_ = truth.now_ms;
        setpoint_sent_ = true;
        if (!repeated && !was_flow_lately(from_f88(word.data))) {
            findings.push_back({Rule::MessagesTellTheState, "setpoint differs from the state"});
        }
    } else if (word.type == WordType::WriteData && !repeated) {
        check_setting(truth, word, findings);
    }
}

std::vector<MessageRules::Finding> MessageRules::check(const Truth& truth, const ThermostatState& state) {
    std::vector<Finding> findings;
    remember(truth, state);
    if (truth.running_ms <= truth.tick_ms) {
        status_sent_ = false;
        setpoint_sent_ = false;
        last_word_ = 0;
    }
    busy_ms_ += truth.input->moments.main_loop_is_busy ? truth.tick_ms : 0;
    if (truth.running_ms <= kFirstWordMs) {
        last_word_ms_ = truth.now_ms;
        busy_ms_ = 0;
        last_status_ms_ = truth.now_ms;
        last_setpoint_ms_ = truth.now_ms;
    }
    for (const std::uint32_t bits : truth.words) {
        last_word_ms_ = truth.now_ms;
        busy_ms_ = 0;
        const std::size_t before = findings.size();
        check_word(truth, bits, findings);
        if (bits != last_word_) {
            last_word_ = bits;
            first_sent_ms_ = truth.now_ms;
        }
        for (std::size_t i = before; i < findings.size(); ++i) {
            findings[i].text += " (" + word_text(bits) + ")";
        }
    }
    check_gaps(truth, findings);
    check_outside_asked(truth, findings);
    return findings;
}

}  // namespace ot3::sim
