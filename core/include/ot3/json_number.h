#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/number_text.h"

namespace ot3 {

/// A number as it stands in JSON text.
struct JsonNumber {
    bool whole = false;        ///< written without fraction and exponent, and it fits 64 bits: 2.0 is not whole
    std::int64_t integer = 0;  ///< only meaningful if `whole`
    float value = 0.0F;        ///< infinite if it is beyond the range of a float
    double precise = 0.0;      ///< the same as `value`, or closer to the text if that has more than 7 digits
};

/// Reads a number that fills the whole text, otherwise nothing. The result is not always the nearest float: 9.9 gives
/// 9.900001. That is how the original reads it, because its JSON library (ArduinoJson 7, source P45) multiplies the
/// digits by powers of ten in single precision as long as they fit.
[[nodiscard]] std::optional<JsonNumber> read_json_number(std::string_view text);

// The functions below write numbers with the digits of the original. `null` if the number is not finite or, as the
// original does it, beyond the range of a float.

/// A float: 6 decimals, fewer from 10 on, so up to 7 digits. 21.299999 is 21.3.
[[nodiscard]] std::string_view write_json_number(float value, control::NumberBuffer& target);
/// A number that was read: 3 decimals more if it had more digits than a float can hold.
[[nodiscard]] std::string_view write_json_number(const JsonNumber& number, control::NumberBuffer& target);
/// A float that has to be the same when it is read again. More digits than the original, where those would not do.
[[nodiscard]] std::string_view write_exact_json_number(float value, control::NumberBuffer& target);

}  // namespace ot3
