#include <string>
#include <utility>
#include <vector>

#include "mqtt_house.h"
#include "note.h"

namespace {

std::vector<std::string>& notes() {
    static std::vector<std::string> lines;
    return lines;
}

}  // namespace

void ot3::network::note_mqtt(std::string_view what, std::string_view detail) {
    notes().push_back(std::string(what) + std::string(detail));
}

std::vector<std::string> ot3::test::take_notes() {
    return std::exchange(notes(), {});
}
