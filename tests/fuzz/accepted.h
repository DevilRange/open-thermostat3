#pragma once

#include <cstdio>
#include <cstdlib>

namespace ot3::test {

/// A place that a fuzz target is there to reach, such as "the answer had a temperature". If every input is refused
/// before it, the target finds nothing, and that looks the same as a part without mistakes.
///
/// The end of a run prints how often each place was reached. If OT3_FUZZ_COUNTS is set, a place that was never reached
/// fails the run. The gate does so for the samples in tests/fuzz/samples/, one or more for every place.
class Accepted {
public:
    explicit Accepted(const char* place) : place_(place), next_(first()) {
        if (next_ == nullptr) {
            static_cast<void>(std::atexit(report));
        }
        first() = this;
    }
    Accepted(const Accepted&) = delete;
    Accepted& operator=(const Accepted&) = delete;
    ~Accepted() = default;

    void count_if(bool was_reached) { count_ += was_reached ? 1U : 0U; }

private:
    static Accepted*& first() {
        static Accepted* place = nullptr;
        return place;
    }

    static void report() {
        bool is_blind = false;
        for (const Accepted* place = first(); place != nullptr; place = place->next_) {
            static_cast<void>(std::fprintf(stderr, "%s%s: %llu\n", place->count_ == 0 ? "NEVER REACHED: " : "reached: ",
                                           place->place_, place->count_));
            is_blind = is_blind || place->count_ == 0;
        }
        if (is_blind && std::getenv("OT3_FUZZ_COUNTS") != nullptr) {
            std::_Exit(EXIT_FAILURE);
        }
    }

    const char* place_;
    Accepted* next_;
    unsigned long long count_ = 0;
};

}  // namespace ot3::test
