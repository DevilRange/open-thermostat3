#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ot3::sim {

/// Everything that can be set from outside: the user's settings, the house, the boiler, the sensors, the line. A run is
/// a list of (time, knob, value). Settings at the start are simply events at time 0, so one reducer handles all of it.
enum class Knob : std::uint8_t {
    // user
    Mode,
    Algorithm,
    TargetC,
    Kp,
    Ki,
    BandTopK,
    BandBottomK,
    CurveOffsetC,
    CurveSlope,
    RoomFilter,
    ChMinC,
    ChMaxC,
    PidFloorC,
    ManualC,
    HeatOnFailure,
    FailureC,
    RoomSource,
    OutsideSource,
    HotWater,
    HotWaterC,
    Legionella,
    LegionellaWeekday,
    ScheduleProgram,
    HoldC,
    HoldMinutes,
    BurnerProtection,  ///< F05: 0 off, 1 gentle, 2 balanced, 3 few starts; the original has none
    SensorFallback,    ///< F01; the rules do not know it, see lost_values.h
    // house and weather
    RoomStartC,
    LossWPerK,
    Window,
    OutsideMeanC,
    OutsideSwingK,
    OutsideDriftK,
    TapMinutes,
    // sensors
    BuiltinWarmerK,  ///< the case is warmer than the room
    BuiltinFault,
    ExternalFault,
    PushedFault,
    BleFault,
    OutsidePushFault,
    WeatherFault,
    PushPeriodS,
    PushLossPercent,
    // boiler and line
    BoilerSimple,
    BoilerOutside,
    BoilerFault,
    BoilerMaxC,
    BoilerUpperC,
    BoilerTank,
    BoilerForgets,
    BoilerLowestKw,
    BoilerWaitS,
    BoilerLowestC,
    BoilerHotLowestC,  ///< range of the hot-water setpoint, ID 48
    BoilerHotHighestC,
    AnswerMs,
    Line,
    Stm32Silent,
    // thermostat, network, clock
    RestartS,
    PowerCutS,
    Network,
    ClockErrorS,
    OneClock,  ///< every task sees the same time, unlike on the device
    TickMs,
    Count,
};

inline constexpr std::size_t kKnobCount = static_cast<std::size_t>(Knob::Count);

struct KnobInfo {
    std::string_view name;
    double start = 0.0;  ///< value without an event
    double lowest = 0.0;
    double highest = 0.0;
};

[[nodiscard]] const KnobInfo& info(Knob knob);
[[nodiscard]] std::optional<Knob> knob_by_name(std::string_view name);

/// The present position of all knobs.
class Knobs {
public:
    Knobs();
    void set(Knob knob, double value) { values_.at(static_cast<std::size_t>(knob)) = value; }
    [[nodiscard]] double operator[](Knob knob) const { return values_.at(static_cast<std::size_t>(knob)); }
    [[nodiscard]] bool is_on(Knob knob) const { return (*this)[knob] != 0.0; }
    [[nodiscard]] int number(Knob knob) const { return static_cast<int>((*this)[knob]); }

private:
    std::array<double, kKnobCount> values_{};
};

struct Event {
    std::int64_t at_ms = 0;
    Knob knob = Knob::Mode;
    double value = 0.0;

    friend bool operator==(const Event&, const Event&) = default;
};

/// A complete run. The same scenario always gives the same run.
struct Scenario {
    std::uint64_t seed = 1;
    std::int64_t duration_ms = 0;
    std::int64_t start_unix_s = 0;       ///< wall clock at the start
    std::uint32_t counter_start_ms = 0;  ///< the thermostat's counter at the start, to come close to its wrap
    std::vector<Event> events;           ///< in order of time

    friend bool operator==(const Scenario&, const Scenario&) = default;

    /// Adds an event and keeps the order; events of the same time stay in the order of their insertion.
    Scenario& at(std::int64_t at_ms, Knob knob, double value);
};

/// The text form in which failing runs are kept. Lines: `seed N`, `duration S`, `start UNIX`, `counter MS`,
/// `at S NAME VALUE`; S in seconds with up to three decimals; # begins a comment.
[[nodiscard]] std::string to_text(const Scenario& scenario);

struct ScenarioOrError {
    std::optional<Scenario> scenario;
    std::string error;  ///< which line is wrong, if there is no scenario
};
[[nodiscard]] ScenarioOrError scenario_from_text(std::string_view text);

inline constexpr std::int64_t kSecondMs = 1000;
inline constexpr std::int64_t kMinuteMs = 60 * kSecondMs;
inline constexpr std::int64_t kHourMs = 60 * kMinuteMs;
inline constexpr std::int64_t kDayMs = 24 * kHourMs;

}  // namespace ot3::sim
