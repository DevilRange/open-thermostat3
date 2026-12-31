#pragma once

namespace ot3::app {

/// ESP-IDF's own parts write only errors and warnings, as in the original (firmware/sdkconfig.defaults). What our parts
/// tell stays visible. Before anything else, because the first lines come from the start.
void show_own_log_lines();

void log_version_and_memory();

/// The watchdog for tasks: a task that joined and does not report for 30 s causes a restart.
namespace watchdog {
void start();
/// The calling task has to report from now on.
void join();
void report();
}  // namespace watchdog

/// Full speed, and light sleep whenever no lock is held (specs/05e, section 10), unless the user forbids it.
class PowerManagement {
public:
    void start(bool may_sleep);
    /// In every pass, with the present setting.
    void follow(bool may_sleep);

private:
    bool may_sleep_ = true;
};

}  // namespace ot3::app
