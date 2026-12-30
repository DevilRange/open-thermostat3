#include <array>
#include <optional>

#include "compose.h"
#include "ot3/json_reader.h"
#include "ot3/number_text.h"
#include "ot3/pushed_temperature.h"
#include "routes.h"

namespace ot3::network {

namespace {

using control::PushResult;

/// Longer texts are no numbers.
constexpr std::size_t kLongestNumberText = 64;

/// A temperature or an integral in a request: a number, or a text with a number (spec 03c, 4.5).
struct Reading {
    std::optional<float> value;
    std::string_view complaint;  ///< empty: the value is good, or there is none
};

Reading reading_of(std::optional<float> value) {
    return {.value = value, .complaint = value.has_value() ? "" : " is not a valid number"};
}

[[gnu::noinline]] Reading read_field(const JsonBody& body, std::string_view name) {
    const JsonValue field = find_member(body, name);
    if (field.type == JsonValue::Type::Null) {
        return {};
    }
    if (field.type != JsonValue::Type::Text) {
        return reading_of(number_of(field));
    }
    std::array<char, kLongestNumberText> characters{};
    const std::optional<std::size_t> length = decode_text(field, characters);
    if (length == 0) {
        return {.value = {}, .complaint = " should be float, but was empty"};
    }
    return reading_of(control::parse_number({characters.data(), length.value_or(0)}));
}

/// What became of a good value. Nothing: it could not be used now.
using Use = std::optional<PushResult>;

Use use_integral(const Job& job, float value) {
    const bool works = !job.fixes->sent_integral_counts || job.main->set_integral(value);
    return works ? Use(PushResult::Taken) : std::nullopt;
}
Use use_room(const Job& job, float value) {
    return job.main->sensors().pushed_room().push(job.main->now_ms(), value);
}
Use use_outside(const Job& job, float value) {
    return job.fixes->sent_outside_counts ? job.main->sensors().pushed_outside().push(job.main->now_ms(), value)
                                          : PushResult::Taken;
}

struct Field {
    std::string_view name;
    Use (*use)(const Job& job, float value) = nullptr;
};
constexpr Field kIntegral = {"ierr", use_integral};

/// The answer to a request with several values: the first bad one makes it an error; if there is none, the text names
/// all good ones that were not used (decision 53).
class Verdict {
public:
    explicit Verdict(const Job& job) : job_(&job) {}

    void refuse(std::string_view name, std::string_view complaint) {
        if (answer_.status == kOk) {
            answer_ = refused(*job_->fixes, compose(job_->buffer, {name, complaint}));
        }
    }
    void note_unused(std::string_view name, std::string_view reason) {
        if (answer_.status == kOk) {
            const std::string_view before = length_ == 0 ? "OK, but not used: " : ", ";
            length_ += compose(job_->buffer.subspan(length_), {before, name, reason}).size();
            answer_.text = {job_->buffer.data(), length_};
        }
    }
    [[nodiscard]] const Answer& answer() const { return answer_; }

private:
    const Job* job_;
    Answer answer_;
    std::size_t length_ = 0;
};

void tell(const Field& field, PushResult result, Verdict& verdict) {
    switch (result) {
        case PushResult::Taken:
        case PushResult::Outdated:  // only for a message that a broker had kept
            break;
        case PushResult::OutOfRange:
            verdict.refuse(field.name, " is outside -40 to 85 \u00b0C");
            break;
        case PushResult::OtherSource:
            verdict.note_unused(field.name, " (another source is chosen)");
            break;
        case PushResult::Jump:
            verdict.note_unused(field.name, " (more than 10 K from the last value; the next one counts)");
            break;
    }
}

Answer use_fields(const Job& job, std::span<const Field> fields) {
    const JsonBody body = body_of(job, JsonReading::MissingValuesAllowed);
    if (const std::optional<Answer> refusal = refuse_broken(job, body)) {
        return *refusal;
    }
    Verdict verdict(job);
    for (const Field& field : fields) {
        const Reading reading = read_field(body, field.name);
        const Use use = reading.value.has_value() ? field.use(job, *reading.value) : PushResult::Taken;
        if (!use.has_value()) {
            verdict.refuse(field.name, " cannot be set now");
        } else if (job.fixes->settings.left_out_told) {
            tell(field, *use, verdict);
        }
        if (!reading.complaint.empty()) {
            verdict.refuse(field.name, reading.complaint);
        }
        if (verdict.answer().status != kOk && !job.fixes->bad_field_stops_no_other) {
            break;
        }
    }
    return verdict.answer();
}

}  // namespace

Answer set_values(const Job& job) {
    constexpr std::array kFields = {kIntegral, Field{"roomTemp", use_room}, Field{"outsideTemp", use_outside}};
    return use_fields(job, kFields);
}

Answer set_integral(const Job& job) {
    return use_fields(job, std::span(&kIntegral, 1));
}

}  // namespace ot3::network
