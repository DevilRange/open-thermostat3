// Any answers of the boiler, at any time, mixed with changes by the user. Checks the rules that always hold for the
// link (decision 0006, no. 4).
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "accepted.h"
#include "fuzz_check.h"
#include "ot3/ot_answers.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"
#include "ot3/ot_link.h"

namespace {

using ot3::link::ControlRequest;
using ot3::link::OpenThermLink;
using ot3::test::Accepted;
using ot3::test::require;

Accepted answer_accepted("answer of the boiler accepted");
Accepted heating("heating asked for on the wire");

/// Takes numbers from the input, 0 after its end.
class Input {
public:
    explicit Input(std::span<const std::uint8_t> bytes) : rest_(bytes) {}

    [[nodiscard]] bool is_empty() const { return rest_.empty(); }
    std::uint8_t byte() {
        if (rest_.empty()) {
            return 0;
        }
        const std::uint8_t result = rest_.front();
        rest_ = rest_.subspan(1);
        return result;
    }
    std::uint32_t word() {
        std::uint32_t result = 0;
        for (int i = 0; i < 4; ++i) {
            result = (result << 8U) | byte();
        }
        return result;
    }
    /// Any bit pattern: also NaN and infinity.
    float number() { return std::bit_cast<float>(word()); }

private:
    std::span<const std::uint8_t> rest_;
};

struct World {
    OpenThermLink link;
    ControlRequest request;
    std::uint32_t now_ms;
    std::uint32_t last_word_ms;
};

void check_word(const World& world, std::uint32_t word, bool is_repeated) {
    const ot3::link::Frame frame = ot3::link::parse_word(word);
    require(ot3::link::has_good_parity(word));
    require(frame.type == ot3::link::MessageType::ReadData || frame.type == ot3::link::MessageType::WriteData);
    if (frame.data_id != ot3::link::data_id::kStatus || is_repeated) {
        return;  // a repeated word keeps its old content, as in the original
    }
    const std::uint32_t status = ot3::link::high_byte(frame.data);
    const bool may_heat = world.request.wishes.heating && !world.link.presence.is_lost(world.now_ms);
    require((status & 1U) == 0 || may_heat);
    heating.count_if((status & 1U) != 0);
}

void pass(World& world, float own_setpoint_c, bool room_known) {
    (void)ot3::link::begin_pass(world.link, world.now_ms, {.own_setpoint_c = own_setpoint_c, .room_known = room_known});
    const bool is_repeated = world.link.repeat.must_repeat(world.now_ms);
    const ot3::link::PassResult result = ot3::link::exchange(world.link, world.now_ms, world.request);
    require(result.sleep_ms <= 500);
    if (result.sent.has_value()) {
        check_word(world, result.sent->word, is_repeated);
        require(ot3::link::TrafficLine(*result.sent, true).text().size() == 10);
        world.last_word_ms = world.now_ms;
    }
}

/// After any input the link has to go on: with a silent STM32 a word goes out at least every 2.1 s.
void check_that_words_flow(World& world) {
    constexpr std::uint32_t kPassMs = 100;
    constexpr std::uint32_t kLongestGapMs = 2100;
    world.last_word_ms = world.now_ms;
    for (std::uint32_t waited_ms = 0; waited_ms < 3 * kLongestGapMs; waited_ms += kPassMs) {
        world.now_ms += kPassMs;
        pass(world, 21.0F, true);
        require(world.now_ms - world.last_word_ms <= kLongestGapMs);
    }
}

void change_something(World& world, Input& input) {
    OpenThermLink& link = world.link;
    switch (input.byte() % 8) {
        case 0:
            world.request.flow_setpoint_c = input.number();
            break;
        case 1:
            world.request.wishes.heating = !world.request.wishes.heating;
            break;
        case 2:
            world.request.wishes.hot_water = !world.request.wishes.hot_water;
            break;
        case 3:
            world.request.cooling_mode = !world.request.cooling_mode;
            world.request.wishes.cooling = input.byte() % 2 == 0;
            break;
        case 4:
            link.dhw_boost.start(world.now_ms, input.byte(), input.number());
            break;
        case 5:
            ot3::link::set_max_modulation(link, input.byte(), input.byte() % 2 == 0);
            break;
        case 6:
            ot3::link::apply_settings(link, {.master_id = input.byte(),
                                             .max_ch_setpoint_c = input.byte(),
                                             .max_modulation_percent = input.byte(),
                                             .dhw_setpoint_c = input.number()});
            break;
        default:
            ot3::link::load_capabilities(link, {.unsupported = input.word(), .quarantined = input.word()});
            break;
    }
}

void answer(World& world, std::uint32_t word, std::uint8_t status) {
    const ot3::link::AnswerResult result =
        ot3::link::handle_answer(world.link, world.now_ms, {.word = word, .status = status});
    require(result.accepted == ot3::link::is_accepted_answer(word));
    answer_accepted.count_if(result.accepted);
    require(world.link.boiler.max_ch_setpoint_c >= 11 && world.link.boiler.max_ch_setpoint_c <= 100);
    require(world.link.boiler.ch_upper_c >= 11 && world.link.boiler.ch_upper_c <= 100);
}

/// Most random words fail the parity check; this one gets past it.
std::uint32_t with_good_parity(std::uint32_t word) {
    return ot3::link::has_good_parity(word) ? word : word ^ (1U << 31U);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Input input(std::span(data, size));
    const std::uint32_t start_ms = input.word();
    World world = {.link = ot3::link::make_link(start_ms), .request = {}, .now_ms = start_ms, .last_word_ms = start_ms};
    while (!input.is_empty()) {
        const std::uint8_t action = input.byte();
        world.now_ms += input.byte() * 8U;
        switch (action % 4) {
            case 0:
                answer(world, input.word(), input.byte());
                break;
            case 1:
                answer(world, with_good_parity(input.word()), input.byte());
                break;
            case 2:
                change_something(world, input);
                break;
            default:
                pass(world, input.number(), input.byte() % 2 == 0);
                break;
        }
    }
    check_that_words_flow(world);
    (void)ot3::link::StatisticsText(world.link.statistics).text();
    return 0;
}
