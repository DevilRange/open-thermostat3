// Vectors of specs/vectors/02-polling.json: every word with its time, and every change of the capability map.
#include <doctest/doctest.h>

#include <functional>
#include <limits>
#include <sstream>
#include <utility>
#include <vector>

#include "ot3/ot_frame.h"
#include "ot_simulation.h"

namespace ot3::test {
namespace {

struct Event {
    std::uint64_t time_ms;
    std::string text;
    bool operator==(const Event&) const = default;
};

struct Recording {
    std::vector<Event> sent;
    std::vector<Event> capability_changes;
};

/// Something that happens to the simulation at a fixed time.
struct Incident {
    std::uint64_t time_ms;
    std::function<void(Simulation&)> happen;
};

std::string hex_word(std::uint32_t word) {
    std::ostringstream text;
    text << std::hex;
    text.width(8);
    text.fill('0');
    text << word;
    return text.str();
}

std::string id_text(std::uint32_t word) {
    const link::Frame frame = link::parse_word(word);
    return std::to_string(frame.data_id) + (frame.type == link::MessageType::WriteData ? "w" : "");
}

/// The incidents of a case. The vectors give them in the name or in "marks".
std::vector<Incident> incidents_of(const std::string& name) {
    const auto peer = [](Peer kind) { return [kind](Simulation& s) { s.set_peer(kind); }; };
    const auto room = [](float room_c) { return [room_c](Simulation& s) { s.set_room(room_c); }; };
    const auto value = [](std::uint8_t id, std::uint16_t data) {
        return [id, data](Simulation& s) { s.set_value(id, data); };
    };
    const auto unknown = [](std::vector<std::uint8_t> ids) {
        return [ids = std::move(ids)](Simulation& s) {
            for (const std::uint8_t id : ids) {
                s.refuse(id, link::MessageType::UnknownDataId);
            }
        };
    };
    if (name == "STM32 silent from the start") {
        return {{0, peer(Peer::Stm32Silent)}};
    }
    if (name == "STM32 falls silent for 90 s") {
        return {{20'000, peer(Peer::Stm32Silent)}, {110'000, peer(Peer::Answering)}};
    }
    if (name.starts_with("no boiler")) {
        return {{0, peer(Peer::BoilerSilent)}};
    }
    if (name.starts_with("boiler lost for 4 s")) {
        return {{10'000, peer(Peer::BoilerSilent)}, {14'000, peer(Peer::Answering)}};
    }
    if (name == "boiler lost for 90 s") {
        return {{20'000, peer(Peer::BoilerSilent)}, {110'000, peer(Peer::Answering)}};
    }
    if (name.starts_with("room temperature unknown")) {
        return {{20'000, room(std::numeric_limits<float>::quiet_NaN())},
                {30'000, peer(Peer::BoilerSilent)},
                {130'000, peer(Peer::Answering)}};
    }
    if (name.starts_with("fault flag set")) {
        return {{0, value(link::data_id::kStatus, 0x0001)}};
    }
    if (name.starts_with("cooling")) {
        return {{0, value(link::data_id::kBoilerConfiguration, 0x0500)}};
    }
    if (name.starts_with("minimal boiler")) {
        return {{0, unknown({28, 27, 15, 18, 33, 26, 32, 116, 120, 127, 125, 9, 100})}};
    }
    return {};
}

Recording record(Simulation& simulation, const std::vector<Incident>& incidents, std::uint64_t duration_ms) {
    Recording recording;
    std::string letters = capability_letters(simulation.fixture().link.capabilities);
    std::size_t next_incident = 0;
    while (true) {
        const bool more = next_incident < incidents.size();
        const std::uint64_t stop_ms = more ? incidents[next_incident].time_ms : duration_ms;
        while (const std::optional<std::uint64_t> time_ms = simulation.step(stop_ms)) {
            if (simulation.sent().has_value()) {
                recording.sent.push_back({*time_ms, hex_word(*simulation.sent())});
            }
            const std::string now = capability_letters(simulation.fixture().link.capabilities);
            if (now != letters) {
                recording.capability_changes.push_back({*time_ms, "caps " + now});
                letters = now;
            }
        }
        if (!more) {
            return recording;
        }
        incidents[next_incident].happen(simulation);
        ++next_incident;
    }
}

std::vector<Event> expected_events(const json::Value& rows, std::string_view prefix) {
    std::vector<Event> events;
    for (const json::Value& row : rows.items()) {
        if (row[1].text().starts_with(prefix)) {
            events.push_back({row[0].integer<std::uint64_t>(), row[1].text()});
        }
    }
    return events;
}

void check_events(const std::vector<Event>& actual, const std::vector<Event>& expected) {
    CHECK(actual.size() == expected.size());
    for (std::size_t i = 0; i < std::min(actual.size(), expected.size()); ++i) {
        if (!(actual[i] == expected[i])) {
            FAIL_CHECK("no. " << i << ": " << actual[i].time_ms << " " << actual[i].text << ", expected "
                              << expected[i].time_ms << " " << expected[i].text);
            return;
        }
    }
}

TEST_CASE("02-polling") {
    const json::Value vectors = load_vectors("02-polling.json");
    REQUIRE(vectors["cases"].size() == 17);
    for (const json::Value& row : vectors["cases"].items()) {
        const std::string& name = row["name"].text();
        CAPTURE(name);
        Simulation simulation({.answer_after_ms = row["answer_after_ms"].integer<std::uint64_t>()});
        set_states(simulation.fixture(), row["state"]);
        const Recording recording = record(simulation, incidents_of(name), row["duration_ms"].integer<std::uint64_t>());
        if (row.has("sent")) {
            check_events(recording.sent, expected_events(row["sent"], ""));
        }
        if (row.has("ids")) {
            std::string ids;
            for (const Event& event : recording.sent) {
                ids += (ids.empty() ? "" : " ") + id_text(hexadecimal(event.text));
            }
            CHECK(ids == row["ids"].text());
        }
        if (row.has("marks")) {
            check_events(recording.capability_changes, expected_events(row["marks"], "caps "));
        }
    }
}

}  // namespace
}  // namespace ot3::test
