#pragma once
#include <lvgl.h>

#include <filesystem>
#include <vector>

namespace ot3::screen_test {

// Writes a square 8-bit RGB picture without compression. 5 and 6 bit colours are spread over 0 to 255, as in the test
// data.
void write_png(const std::filesystem::path& path, const std::vector<lv_color_t>& pixels, int size);

struct Rgb {
    int red;
    int green;
    int blue;
};
[[nodiscard]] Rgb spread(lv_color_t color);

}  // namespace ot3::screen_test
