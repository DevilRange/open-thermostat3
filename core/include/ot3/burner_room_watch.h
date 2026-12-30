#pragma once

#include <cstdint>

namespace ot3::control {

/// Burner protection (F05), "A room that cools too fast": looks for 30 minutes after every rest whether the room got
/// too cool all the same. Two such rests in a row are needed, because one alone also comes from an opened window.
class RoomWatch {
public:
    struct Pass {
        std::uint32_t now_ms = 0;
        float target_c = 0.0F;
        float too_cool_k = 0.0F;
        float limit_k = 0.0F;             ///< the comfort limit
        bool is_without_verdict = false;  ///< hot water, or burner protection steps aside
    };

    /// At the start of every pass, before the rules. True: the second bad rest in a row.
    [[nodiscard]] bool finds_fast_room(const Pass& pass);
    /// A rest is over, by time or because the room is too cool.
    void begin(std::uint32_t now_ms, float target_c);
    /// The next rest begins, so the last one was good if nobody has noticed anything yet.
    void end_as_good();

private:
    bool watching_ = false;
    std::uint8_t bad_in_a_row_ = 0;
    std::uint32_t from_ms_ = 0;
    float target_c_ = 0.0F;
};

}  // namespace ot3::control
