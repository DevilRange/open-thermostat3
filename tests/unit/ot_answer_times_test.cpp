// B131: whatever the STM32 answers, and whenever the task takes the answer, the next word goes out in time.
#include <doctest/doctest.h>

#include <array>
#include <vector>

#include "../ot_boiler_word.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"
#include "ot3/ot_link.h"

namespace ot3::link {
namespace {

constexpr std::uint32_t kLongestGapMs = 2100;
constexpr std::uint32_t kHalfOfCounter = 1U << 31U;

enum class Arrival : std::uint8_t { Nothing, Good, Twice, Late, WrongId, Invalid, Unknown, Damaged, Timeout };
constexpr std::array kArrivals = {Arrival::Nothing, Arrival::Good,    Arrival::Twice,
                                  Arrival::Late,    Arrival::WrongId, Arrival::Invalid,
                                  Arrival::Unknown, Arrival::Damaged, Arrival::Timeout};

/// Where in a pass the task takes the answer.
enum class Place : std::uint8_t { BeforePass, BeforeControl, AfterControl, AfterPass };
constexpr std::array kPlaces = {Place::BeforePass, Place::BeforeControl, Place::AfterControl, Place::AfterPass};

/// A link whose second word goes out at `sent_ms`; the first one was answered.
class Line {
public:
    explicit Line(std::uint32_t sent_ms) : link_(make_link(sent_ms - 700)) {
        now_ms_ = sent_ms - 700;
        pass(Arrival::Good, Place::AfterPass, 0);
        first_id_ = present_id();
        now_ms_ = sent_ms;
        pass(Arrival::Nothing, Place::AfterPass, 0);
        CHECK(present_id() != first_id_);
    }

    /// A pass after `later_ms`, in which an answer is taken that has waited in the queue. Returns whether a word went
    /// out after it.
    bool answer(std::uint32_t later_ms, Arrival arrival, Place place, std::uint32_t queued_ms) {
        now_ms_ += later_ms;
        return pass(arrival, place, queued_ms) && place != Place::AfterPass;
    }

    /// Time until the next word goes out if nothing more arrives, or more than the longest gap.
    std::uint32_t time_to_next_word() {
        std::uint32_t waited_ms = 0;
        bool is_sent = false;
        while (!is_sent && waited_ms <= kLongestGapMs) {
            const std::uint32_t step_ms = sleep_ms_ > 0 ? sleep_ms_ : 1;
            waited_ms += step_ms;
            now_ms_ += step_ms;
            is_sent = pass(Arrival::Nothing, Place::AfterPass, 0);
        }
        return waited_ms;
    }

private:
    [[nodiscard]] std::uint8_t present_id() const { return parse_word(link_.last_word).data_id; }

    bool pass(Arrival arrival, Place place, std::uint32_t queued_ms) {
        const auto take_at = [&](Place here) {
            for (const OpenThermAnswer& answer : here == place ? answers(arrival) : std::vector<OpenThermAnswer>{}) {
                (void)handle_answer(link_, now_ms_ - queued_ms, answer);
            }
        };
        take_at(Place::BeforePass);
        (void)begin_pass(link_, now_ms_, {.own_setpoint_c = 21.0F, .room_known = true});
        take_at(Place::BeforeControl);
        const ControlRequest request = {.wishes = {.heating = !link_.presence.is_lost(now_ms_), .hot_water = true}};
        take_at(Place::AfterControl);
        const PassResult result = exchange(link_, now_ms_, request);
        sleep_ms_ = result.sleep_ms;
        take_at(Place::AfterPass);
        return result.sent.has_value();
    }

    [[nodiscard]] std::vector<OpenThermAnswer> answers(Arrival arrival) const {
        const auto answer = [](MessageType type, std::uint8_t id, std::uint8_t status) {
            return OpenThermAnswer{.word = test::boiler_word(type, id, 0x0303), .status = status};
        };
        const OpenThermAnswer good = answer(MessageType::ReadAck, present_id(), answer_status::kSuccess);
        switch (arrival) {
            case Arrival::Nothing:
                return {};
            case Arrival::Good:
                return {good};
            case Arrival::Twice:
                return {good, good};
            case Arrival::Late:
                return {answer(MessageType::ReadAck, first_id_, answer_status::kSuccess)};
            case Arrival::WrongId:
                return {answer(MessageType::ReadAck, data_id::kPressure, answer_status::kSuccess)};
            case Arrival::Invalid:
                return {answer(MessageType::DataInvalid, present_id(), answer_status::kInvalid)};
            case Arrival::Unknown:
                return {answer(MessageType::UnknownDataId, present_id(), answer_status::kInvalid)};
            case Arrival::Damaged:
                return {{.word = good.word ^ 1U, .status = answer_status::kInvalid}};
            case Arrival::Timeout:
                return {{.word = 0, .status = answer_status::kTimeout}};
        }
        return {};
    }

    OpenThermLink link_;
    std::uint32_t now_ms_ = 0;
    std::uint32_t sleep_ms_ = 0;
    std::uint8_t first_id_ = 0;
};

void check_every_order(std::uint32_t sent_ms, std::uint32_t age_ms) {
    CAPTURE(sent_ms);
    CAPTURE(age_ms);
    for (const Arrival arrival : kArrivals) {
        for (const Place place : kPlaces) {
            for (const std::uint32_t queued_ms : {0U, 100U, 500U}) {
                CAPTURE(static_cast<int>(arrival));
                CAPTURE(static_cast<int>(place));
                CAPTURE(queued_ms);
                Line line(sent_ms);
                const bool is_sent = line.answer(age_ms, arrival, place, queued_ms);
                CHECK((is_sent || line.time_to_next_word() <= kLongestGapMs));
                CHECK(line.time_to_next_word() <= kLongestGapMs);
            }
        }
    }
}

TEST_CASE("B131: the next word goes out within 2.1 s after any answer, at any place of a pass and any age") {
    // An age of 2^32 ms, the whole counter, is the same as 0.
    const std::array<std::uint32_t, 8> ages_ms = {0, 99, 100, 101, 1999, 2000, 2001, kHalfOfCounter};
    for (const std::uint32_t sent_ms :
         {1000U, kHalfOfCounter - 1000, kHalfOfCounter, 0U - 2001, 0U - 2000, 0U - 100, 0U}) {
        for (const std::uint32_t age_ms : ages_ms) {
            check_every_order(sent_ms, age_ms);
        }
    }
}

}  // namespace
}  // namespace ot3::link
