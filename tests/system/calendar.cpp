#include "calendar.h"

#include <chrono>

namespace ot3::sim {

namespace {

using std::chrono::sys_days;
using std::chrono::sys_seconds;

sys_seconds change_of_time(std::chrono::year year, std::chrono::month month) {
    return sys_days{year / month / std::chrono::Sunday[std::chrono::last]} + std::chrono::hours{1};
}

bool is_summer_time(sys_seconds time) {
    const auto year = std::chrono::year_month_day{std::chrono::floor<std::chrono::days>(time)}.year();
    return time >= change_of_time(year, std::chrono::March) && time < change_of_time(year, std::chrono::October);
}

}  // namespace

WallClock central_european_time(std::int64_t unix_s) {
    const sys_seconds utc{std::chrono::seconds{unix_s}};
    const sys_seconds local = utc + std::chrono::hours{is_summer_time(utc) ? 2 : 1};
    const sys_days day = std::chrono::floor<std::chrono::days>(local);
    const std::chrono::hh_mm_ss time_of_day{local - day};
    const auto year = std::chrono::year_month_day{day}.year();

    WallClock clock;
    clock.valid = true;
    clock.unix_s = unix_s;
    clock.weekday = static_cast<std::uint8_t>(std::chrono::weekday{day}.c_encoding());
    clock.hour = static_cast<std::uint8_t>(time_of_day.hours().count());
    clock.minute = static_cast<std::uint8_t>(time_of_day.minutes().count());
    clock.day_of_year = static_cast<std::uint16_t>((day - sys_days{year / std::chrono::January / 1}).count());
    return clock;
}

std::int64_t utc_midnight(int year, int month, int day) {
    const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)},
                                           std::chrono::day{static_cast<unsigned>(day)}};
    return std::chrono::duration_cast<std::chrono::seconds>(sys_days{date}.time_since_epoch()).count();
}

}  // namespace ot3::sim
