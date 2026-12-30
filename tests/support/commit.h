// The commit that a program was built from, for tools whose results are kept (tools/hw/moving_all.py).
#pragma once

namespace ot3::test {

/// As `git describe` names it, with "-dirty" if a file was changed; empty if Git did not know it.
[[nodiscard]] const char* commit_of_program();

}  // namespace ot3::test
