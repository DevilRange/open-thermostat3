#include "web_memory.h"

#include <esp_attr.h>

namespace ot3::reserved {

network::WebMemory& web_memory() {
    EXT_RAM_BSS_ATTR static network::WebMemory memory;
    return memory;
}

}  // namespace ot3::reserved
