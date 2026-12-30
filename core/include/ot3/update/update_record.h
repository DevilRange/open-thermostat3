#pragma once

#include <cstdint>

#include "ot3/storage.h"
#include "ot3/update/firmware_file.h"
#include "ot3/update/fixed_text.h"
#include "ot3/update/sha256.h"

namespace ot3::update {

enum class Outcome : std::uint8_t {
    Pending,    ///< about to start, or on trial
    Confirmed,  ///< passed its trial
    Returned,   ///< did not work; the version before it runs again
    Kept,       ///< did not work, but runs on, because there was nothing to return to
};

/// Why a version was left (F08, section 5).
enum class ReturnReason : std::uint8_t {
    None,
    Crash,
    Stm32,
    Wifi,
    Web,
    Settings,
    Restarts,
    User,  ///< the owner ended the trial; needs no notice
};

/// Whether the vendor's version ran since this one did (F11, B2): then settings of ours act again that it did not know.
enum class Visit : std::uint8_t {
    None,
    Leaving,  ///< the vendor's version was chosen; whether it stayed shows at the next start of ours
    Back,     ///< ours came from outside; until the user has answered
};

/// What is not part of the thermostat but heats nobody if it is gone. It does not end a trial, because the owner may
/// just have switched it off; the page tells it.
struct Partners {
    bool boiler;
    bool room;  ///< the chosen room sensor, not the built-in one that stands in for it
};

[[nodiscard]] constexpr bool has_any(const Partners& partners) {
    return partners.boiler || partners.room;
}

/// Those of `partners` that are not in `others`.
[[nodiscard]] constexpr Partners without(const Partners& partners, const Partners& others) {
    return {.boiler = partners.boiler && !others.boiler, .room = partners.room && !others.room};
}

[[nodiscard]] constexpr Partners in_both(const Partners& one, const Partners& other) {
    return {.boiler = one.boiler && other.boiler, .room = one.room && other.room};
}

/// Who had answered when a change of version began.
struct Answered {
    bool stm32 = true;
    Partners partners{};  ///< nobody, if that is not known
};

/// The last change of version (F08, section 9). Two different versions of this firmware read and write it.
struct UpdateRecord {
    using Text = FixedText<FileFacts::kTextBytes>;

    Text from;
    Text to;
    Digest build{};     ///< of `to`; tells whether it is the one that runs now
    Answered before{};  ///< the STM32 must answer after the change too, if it did before
    Outcome outcome = Outcome::Pending;
    ReturnReason reason = ReturnReason::None;
    bool is_seen = false;     ///< the notice on the page was closed
    std::uint8_t starts = 0;  ///< so many times `to` has started without being confirmed
    Partners lost{};          ///< had answered before the change, but not at the confirmation, nor since then
};

/// Whether the bootloader of this unit starts a new version on trial. It shows only when one starts for the first time.
enum class Bootloader : std::uint8_t { Unknown, KnowsTrials, Old };

/// Keeps the record in the namespace "ot3-update". Its layout may only grow at the end, because older versions read it.
class RecordStore {
public:
    explicit RecordStore(Storage& storage) : storage_(storage) {}
    ~RecordStore() = default;
    RecordStore(const RecordStore&) = delete;
    RecordStore& operator=(const RecordStore&) = delete;
    RecordStore(RecordStore&&) = delete;
    RecordStore& operator=(RecordStore&&) = delete;

    /// False if there is none that can be read; then `record` is as new.
    [[nodiscard]] bool load(UpdateRecord& record);
    [[nodiscard]] bool save(const UpdateRecord& record);
    void erase();

    [[nodiscard]] Bootloader bootloader();
    void note_bootloader(Bootloader now);

    [[nodiscard]] Visit visit();
    void note_visit(Visit now);

    /// The self-test of the storage: writes a value that was not there before and reads it back.
    [[nodiscard]] bool works();

private:
    Storage& storage_;
};

}  // namespace ot3::update
