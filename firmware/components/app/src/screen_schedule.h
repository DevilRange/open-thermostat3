#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/board/pinned.h"
#include "ot3/schedule_text.h"
#include "ot3/screen/actions.h"
#include "ot3/screen/view.h"
#include "ot3/settings.h"
#include "ot3/storage.h"
#include "plan_part.h"

namespace ot3::app {

/// Memory for the points of the week as the schedule page shows them: 5.7 KB, see reserved_memory.h.
struct SchedulePoints {
    /// The shortest point is {t:'0:0',v:5} with a comma. So there is room for every point that can be stored; only
    /// hundreds of empty entries, {}, could take it away. The rest would then not be shown.
    static constexpr std::size_t kShortest = 14;
    static constexpr std::size_t kMost = Storage::kLongestText / kShortest;

    struct Place {
        std::int16_t minute = 0;   ///< of the day; after its end without a usable time
        std::uint16_t number = 0;  ///< in the text, among the points of its day
    };
    std::array<screen::SchedulePoint, kMost> rows;  ///< day by day, those of a day by time
    std::array<Place, kMost> places;                ///< of the row with the same index
};

/// The weekly schedule on the screen (specs/05d, sections 10, 11 and 14). A change goes into the setting, as one from
/// the web page does; the plan notices it in its next pass. Belongs to the main loop.
class ScreenSchedule : private board::Pinned {
public:
    /// All of them live as long as the object.
    ScreenSchedule(settings::Settings& settings, PlanPart& plan, SchedulePoints& points)
        : settings_(settings), plan_(plan), points_(points) {}

    /// Fills in the points of the week. The texts are valid until a text setting changes. The stored text is read only
    /// after a change, because that takes some milliseconds. Points that never act are among them, as in the original
    /// (docs/design-decisions.md, 69).
    void show(screen::View& view);
    /// Fills in the point that acts next, the same as on the web page (docs/design-decisions.md, 70). The text is valid
    /// until the next call. Not while another task may be starting the plan.
    void show_next_point(screen::View& view);

    /// The point with this index in the last View. If the schedule has changed since then, nothing happens: another
    /// point could be there now.
    void remove(screen::Weekday day, std::size_t index);
    /// False if there is no room for the point. Then no day has got it.
    [[nodiscard]] bool add(const screen::NewSchedulePoint& point);

private:
    [[nodiscard]] bool has_changed() const;
    void read(std::string_view text);
    [[nodiscard]] std::size_t read_day(std::string_view text, std::size_t day, std::size_t first);
    void insert_row(std::size_t first, std::size_t end, const schedule::Entry& entry, std::uint16_t number);
    [[nodiscard]] std::span<char> room_for_text();

    settings::Settings& settings_;
    PlanPart& plan_;
    SchedulePoints& points_;
    std::array<std::span<const screen::SchedulePoint>, screen::kDaysPerWeek> days_;
    const char* read_at_ = nullptr;    ///< where the text stood when the points were read; not read yet: nullptr
    std::uint32_t read_revision_ = 0;  ///< of the settings
    bool is_readable_ = false;         ///< that text is a schedule
    schedule::ClockText next_time_{};  ///< the text in the last View
};

}  // namespace ot3::app
