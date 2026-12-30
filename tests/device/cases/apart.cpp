#include "cases/apart.h"

#include <doctest/doctest.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <iostream>

namespace {

int& failed_checks() {
    static int count = 0;
    return count;
}

/// Counts; the messages come from doctest's own reporter.
struct Failures : doctest::IReporter {
    explicit Failures(const doctest::ContextOptions& /*options*/) {}
    void report_query(const doctest::QueryData& /*data*/) override {}
    void test_run_start() override {}
    void test_run_end(const doctest::TestRunStats& /*stats*/) override {}
    void test_case_start(const doctest::TestCaseData& /*data*/) override {}
    void test_case_reenter(const doctest::TestCaseData& /*data*/) override {}
    void test_case_end(const doctest::CurrentTestCaseStats& /*stats*/) override {}
    void test_case_exception(const doctest::TestCaseException& /*data*/) override {}
    void subcase_start(const doctest::SubcaseSignature& /*data*/) override {}
    void subcase_end() override {}
    void log_assert(const doctest::AssertData& data) override { failed_checks() += data.m_failed ? 1 : 0; }
    void log_message(const doctest::MessageData& /*data*/) override {}
    void test_case_skipped(const doctest::TestCaseData& /*data*/) override {}
};
REGISTER_LISTENER("failures", 1, Failures);

}  // namespace

namespace ot3::device_test {

void apart(const std::function<void()>& body) {
    static_cast<void>(std::fflush(nullptr));
    std::cout.flush();
    const pid_t child = fork();
    REQUIRE(child >= 0);
    if (child == 0) {
        failed_checks() = 0;
        try {
            body();
        } catch (...) {  // also a REQUIRE that failed
            ++failed_checks();
        }
        std::cout.flush();
        static_cast<void>(std::fflush(nullptr));
        _exit(failed_checks() == 0 ? 0 : 1);
    }
    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    CHECK_MESSAGE(status == 0, "failed in its own process, see above");
}

}  // namespace ot3::device_test
