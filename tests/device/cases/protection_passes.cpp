// The code of burner protection (F05) as calls in the trace, so that a test can see that none of it ran. The linker
// puts these functions in the place of the real ones (--wrap, CMakeLists.txt).
#include "boiler_part.h"
#include "burner_log.h"
#include "ot3/burner_diary.h"
#include "ot3/burner_protection.h"
#include "sim/board.h"
#include "sim/kernel.h"

namespace {

using ot3::app::BoilerPart;
using ot3::app::BurnerLog;
using ot3::control::BurnerDiary;
using ot3::control::BurnerProtection;
using ot3::control::BurnerReport;
using ot3::control::ProtectionLevel;
using ot3::control::ProtectionNotes;
using ot3::control::ProtectionPass;
using ot3::control::ProtectionState;

void note(const char* part) {
    if (ot3::sim::Board::is_there()) {
        ot3::sim::Kernel::current().record("burner_code", {{"part", part}});
    }
}

}  // namespace

extern "C" {
// BurnerProtection::holds_back()
bool __real__ZN3ot37control16BurnerProtection10holds_backERKNS0_14ProtectionPassERKNS0_15ProtectionLevelERNS0_15ProtectionNotesE(
    BurnerProtection* protection, const ProtectionPass& pass, const ProtectionLevel& level, ProtectionNotes& notes);
bool __wrap__ZN3ot37control16BurnerProtection10holds_backERKNS0_14ProtectionPassERKNS0_15ProtectionLevelERNS0_15ProtectionNotesE(
    BurnerProtection* protection, const ProtectionPass& pass, const ProtectionLevel& level, ProtectionNotes& notes) {
    note("rules");
    return __real__ZN3ot37control16BurnerProtection10holds_backERKNS0_14ProtectionPassERKNS0_15ProtectionLevelERNS0_15ProtectionNotesE(
        protection, pass, level, notes);
}

// BurnerDiary::follow()
void __real__ZN3ot37control11BurnerDiary6followERKNS0_14ProtectionPassERKNS0_15ProtectionStateE(
    BurnerDiary* diary, const ProtectionPass& pass, const ProtectionState& present);
void __wrap__ZN3ot37control11BurnerDiary6followERKNS0_14ProtectionPassERKNS0_15ProtectionStateE(
    BurnerDiary* diary, const ProtectionPass& pass, const ProtectionState& present) {
    note("diary");
    __real__ZN3ot37control11BurnerDiary6followERKNS0_14ProtectionPassERKNS0_15ProtectionStateE(diary, pass, present);
}

// BurnerLog::pass(), in the main loop
void __real__ZN3ot33app9BurnerLog4passERKNS0_10BoilerPartERNS_7control12BurnerReportE(BurnerLog* log,
                                                                                      const BoilerPart& boiler,
                                                                                      BurnerReport& report);
void __wrap__ZN3ot33app9BurnerLog4passERKNS0_10BoilerPartERNS_7control12BurnerReportE(BurnerLog* log,
                                                                                      const BoilerPart& boiler,
                                                                                      BurnerReport& report) {
    note("log");
    __real__ZN3ot33app9BurnerLog4passERKNS0_10BoilerPartERNS_7control12BurnerReportE(log, boiler, report);
}
}

// BurnerDiary::report(). By label, because clang does not let a function of C return a class.
BurnerReport real_report(const BurnerDiary* diary) __asm__("__real__ZNK3ot37control11BurnerDiary6reportEv");
BurnerReport counted_report(const BurnerDiary* diary) __asm__("__wrap__ZNK3ot37control11BurnerDiary6reportEv");
BurnerReport counted_report(const BurnerDiary* diary) {
    note("report");
    return real_report(diary);
}
