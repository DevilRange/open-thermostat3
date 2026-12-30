// F05, burner protection: what it learns from the boiler and from the settings. Every expected value is from
// docs/features/F05-burner-protection.md.
#include <doctest/doctest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "control_rig.h"
#include "memory_storage.h"
#include "ot3/ot_answers.h"
#include "ot3/ot_frame.h"
#include "ot3/ot_link.h"
#include "ot3/settings_backup.h"
#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"
#include "stm32_bytes.h"
#include "thermostat_core.h"

namespace {

using namespace ot3;
using link::MessageType;

constexpr std::uint8_t kChActive = 2;
constexpr std::uint8_t kDhwActive = 4;
constexpr std::uint8_t kFlame = 8;

void answer(link::OpenThermLink& boiler, std::uint32_t now_ms, MessageType type, std::uint8_t id, std::uint16_t data) {
    std::uint32_t word = static_cast<std::uint32_t>(type) << 28U | std::uint32_t{id} << 16U | data;
    word |= link::has_good_parity(word) ? 0U : 0x8000'0000U;
    (void)link::handle_answer(boiler, now_ms, {.word = word, .status = link::answer_status::kSuccess});
}

bool is_old(link::OpenThermLink& boiler, std::uint32_t now_ms) {
    boiler.status.update(now_ms);
    return boiler.status.is_lost(now_ms);
}

TEST_CASE("F05: the bits of ID 0 are old after more than 30 s, also counted from the start") {
    for (const std::uint32_t start_ms : {1000U, 0U - 20'000U}) {  // the second one wraps meanwhile
        link::OpenThermLink boiler = link::make_link(start_ms, {});
        CHECK_FALSE(is_old(boiler, start_ms));
        CHECK_FALSE(is_old(boiler, start_ms + 30'000));
        CHECK(is_old(boiler, start_ms + 30'001));
        answer(boiler, start_ms + 40'000, MessageType::ReadAck, 0, kFlame);
        CHECK_FALSE(is_old(boiler, start_ms + 70'000));
        CHECK(is_old(boiler, start_ms + 70'001));
    }
}

TEST_CASE("F05: only READ-ACK and WRITE-ACK of ID 0 make its bits fresh") {
    struct Case {
        MessageType type;
        std::uint8_t id;
        bool is_fresh;
    };
    for (const Case& now : {Case{MessageType::ReadAck, 0, true}, Case{MessageType::WriteAck, 0, true},
                            Case{MessageType::DataInvalid, 0, false}, Case{MessageType::UnknownDataId, 0, false},
                            Case{MessageType::ReadData, 0, false}, Case{MessageType::ReadAck, 25, false}}) {
        CAPTURE(static_cast<int>(now.type));
        CAPTURE(static_cast<int>(now.id));
        link::OpenThermLink boiler = link::make_link(0, {});
        answer(boiler, 25'000, now.type, now.id, kFlame);
        CHECK(is_old(boiler, 40'000) != now.is_fresh);
        CHECK_FALSE(boiler.presence.is_lost(40'000));  // the link itself has its own 60 s
    }
}

TEST_CASE("F05: old bits stay old until the next answer, also when the counter comes round again") {
    link::OpenThermLink boiler = link::make_link(1000, {});
    answer(boiler, 2000, MessageType::ReadAck, 0, kFlame);
    CHECK(is_old(boiler, 40'000));
    CHECK(is_old(boiler, 2500));  // 49.7 days later
    answer(boiler, 3000, MessageType::DataInvalid, 0, kFlame);
    CHECK(is_old(boiler, 3000));
    answer(boiler, 4000, MessageType::ReadAck, 0, 0);
    CHECK_FALSE(is_old(boiler, 4000));
}

TEST_CASE("F05: an answer with a time just after that of the pass is new, not 49.7 days old") {
    link::OpenThermLink boiler = link::make_link(1000, {});
    answer(boiler, 20'005, MessageType::ReadAck, 0, kFlame);
    CHECK_FALSE(is_old(boiler, 20'000));
    CHECK_FALSE(is_old(boiler, 50'005));
    CHECK(is_old(boiler, 50'006));
}

/// The whole core with constant water temperature and Balanced, a room 0.2 K too cool, one pass per second.
struct WholeCore {
    WholeCore() : core({}, {}, 1000, builtin, hybrid) {
        input.now_ms = 1000;
        input.settings.sensors.room_source = control::RoomSource::Pushed;
        input.settings.heating.mode = control::HeatingMode::Heat;
        input.settings.heating.algorithm = control::Algorithm::ConstantFlow;
        input.settings.heating.room_setpoint_c = 21.0F;
        input.settings.heating.burner_protection.level = 2;
        input.settings_changed = true;
    }
    /// Seconds in which the boiler sends this status, or this other answer, or nothing.
    void run(int seconds, std::optional<std::uint16_t> status, std::uint8_t id = 0) {
        for (int second = 0; second < seconds; ++second) {
            input.now_ms += 1000;
            input.pushed_room_c = second_ < 60 ? 20.8F : 21.0F;  // too cool at first, so that it heats
            ++second_;
            std::vector<std::uint8_t> bytes;
            if (status.has_value()) {
                std::uint32_t word = 0x4000'0000U | std::uint32_t{id} << 16U | *status;
                word |= link::has_good_parity(word) ? 0U : 0x8000'0000U;
                bytes = test::Stm32Bytes::answer(word, link::answer_status::kSuccess);
            }
            input.from_stm32 = bytes;
            std::vector<std::uint8_t> words;
            core.step(input, words);
            input.settings_changed = false;
        }
    }
    [[nodiscard]] control::AsideCase aside() const {
        return core.boiler().controller().burner_protection().notes.aside;
    }
    [[nodiscard]] bool is_held_back() const { return core.boiler().controller().burner_protection().is_held_back; }
    [[nodiscard]] bool wants_heat() const { return core.boiler().controller().flow_setpoint() > kIdleFlowC; }

    test::FakeBuiltin builtin;
    test::FakeHybrid hybrid;
    test::CoreInput input;
    test::ThermostatCore core;
    int second_ = 0;
};

TEST_CASE("F05: after a start without an answer it steps aside after 30 s, until the first one of ID 0") {
    WholeCore house;
    for (int second = 0; second < 29; ++second) {
        house.run(1, std::nullopt);
        CHECK_FALSE(house.is_held_back());
    }
    house.run(3, std::nullopt);
    CHECK(house.aside() == control::AsideCase::NoAnswer);
    house.run(60, 0x1900, 25);  // the boiler answers, but not to ID 0
    CHECK(house.aside() == control::AsideCase::NoAnswer);
    CHECK(house.wants_heat());
    house.run(2, 0);
    CHECK(house.aside() == control::AsideCase::None);
    house.run(600, 0);
    CHECK(house.wants_heat());
}

TEST_CASE("F05: a loss during a rest gives heat back after 30 s, and the rest does not come back with the answers") {
    WholeCore house;
    house.run(600, 0);
    house.run(240, kFlame | kChActive);
    house.run(60, 0);
    REQUIRE(house.is_held_back());
    house.run(29, std::nullopt);
    CHECK(house.is_held_back());
    house.run(3, std::nullopt);
    CHECK(house.aside() == control::AsideCase::NoAnswer);
    CHECK(house.wants_heat());
    house.run(10, 0);
    CHECK(house.aside() == control::AsideCase::None);
    house.run(600, 0);
    CHECK(house.wants_heat());

    house.run(240, kFlame | kChActive);  // the same with a loss of the whole link, which takes 60 s
    house.run(60, 0);
    REQUIRE(house.is_held_back());
    house.run(300, std::nullopt);
    CHECK(house.aside() == control::AsideCase::NoAnswer);
    house.run(10, 0);
    CHECK(house.aside() == control::AsideCase::None);
    CHECK(house.wants_heat());
}

TEST_CASE("F05: a bit counts if it is confirmed or in the latest answer") {
    link::OpenThermLink boiler = link::make_link(0, {});
    const auto bits_after = [&boiler](std::uint16_t status) {
        answer(boiler, 1000, MessageType::ReadAck, 0, status);
        return link::burn_bits(boiler.boiler);
    };
    CHECK_FALSE(link::burn_bits(boiler.boiler).flame);
    link::BurnBits bits = bits_after(kFlame | kChActive);  // seen once
    CHECK(bits.flame);
    CHECK(bits.ch_active);
    CHECK_FALSE(bits.dhw_active);
    (void)bits_after(kFlame | kChActive);  // twice: confirmed
    bits = bits_after(kDhwActive);         // a short tap in one answer only
    CHECK(bits.dhw_active);
    CHECK(bits.flame);  // still confirmed
    CHECK(bits.ch_active);
    bits = bits_after(kDhwActive);
    CHECK(bits.dhw_active);
    CHECK_FALSE(bits.flame);
    CHECK_FALSE(bits.ch_active);
    bits = bits_after(0);
    CHECK(bits.dhw_active);
    bits = bits_after(0);
    CHECK_FALSE(bits.dhw_active);
}

TEST_CASE("F05 settings: what is taken, by the page and from a backup, and what is ignored") {
    using settings::Id;
    struct Case {
        const char* name;
        const char* sent;
        bool is_taken;
    };
    for (const Case& now :
         {Case{"burnerProt", "3", true}, Case{"burnerProt", "0", true}, Case{"burnerProt", "4", false},
          Case{"burnerProt", "-1", false}, Case{"bpRest", "10", true}, Case{"bpRest", "45", true},
          Case{"bpRest", "0", true}, Case{"bpRest", "5", false}, Case{"bpRest", "46", false},
          Case{"bpLimit", "0.1", true}, Case{"bpLimit", "0.5", true}, Case{"bpLimit", "0", true},
          Case{"bpLimit", "0.05", false}, Case{"bpLimit", "0.6", false}, Case{"bpLimit", "\"0.3\"", false}}) {
        CAPTURE(std::string(now.name));
        CAPTURE(std::string(now.sent));
        const std::string body = std::string("{\"") + now.name + "\":" + now.sent + "}";
        settings::Settings by_page;
        settings::Settings restored;
        for (settings::Settings* const before : {&by_page, &restored}) {
            before->set<Id::BurnerProt>(1);
            before->set<Id::BpRest>(20);
            before->set<Id::BpLimit>(0.4F);
        }
        const settings::ConfigOutcome outcome = settings::save_config(by_page, body, {});
        CHECK(outcome.refusal == settings::Refusal::None);
        CHECK(outcome.not_taken.names().empty() == now.is_taken);
        const bool is_kept =
            by_page.get<Id::BurnerProt>() == 1 && by_page.get<Id::BpRest>() == 20 && by_page.get<Id::BpLimit>() == 0.4F;
        CHECK(is_kept != now.is_taken);
        CHECK(settings::restore_backup(restored, body, {}).refusal == settings::Refusal::None);
        CHECK(restored.get<Id::BurnerProt>() == by_page.get<Id::BurnerProt>());
        CHECK(restored.get<Id::BpRest>() == by_page.get<Id::BpRest>());
        CHECK(restored.get<Id::BpLimit>() == by_page.get<Id::BpLimit>());
    }
}

TEST_CASE("F05 settings: kept in our own place, off when missing or damaged") {
    using settings::Id;
    test::FlashInMemory storage;
    settings::Settings settings;
    CHECK(settings::load_settings(settings, storage, {}).none());
    CHECK(settings.get<Id::BurnerProt>() == 0);
    CHECK(settings.get<Id::BpRest>() == 0);
    CHECK(settings.get<Id::BpLimit>() == 0.0F);
    for (const Id id : {Id::BurnerProt, Id::BpRest, Id::BpLimit}) {
        CHECK(settings::is_ours(id));
    }
    storage.ours.put("burnerProt", std::uint8_t{2});
    storage.ours.put("bpRest", std::uint8_t{30});
    storage.ours.put("bpLimit", 0.4F);
    settings::Settings restarted;
    CHECK(settings::load_settings(restarted, storage, {}).none());
    CHECK(restarted.get<Id::BurnerProt>() == 2);
    CHECK(restarted.get<Id::BpRest>() == 30);
    CHECK(restarted.get<Id::BpLimit>() == 0.4F);
    storage.ours.put("burnerProt", std::uint8_t{4});
    storage.ours.put("bpRest", std::uint8_t{9});
    storage.ours.put("bpLimit", std::numeric_limits<float>::quiet_NaN());
    settings::Settings damaged;
    CHECK(settings::load_settings(damaged, storage, {}).count() == 3);
    CHECK(damaged.get<Id::BurnerProt>() == 0);
    CHECK(damaged.get<Id::BpRest>() == 0);
    CHECK(damaged.get<Id::BpLimit>() == 0.0F);
}

}  // namespace
