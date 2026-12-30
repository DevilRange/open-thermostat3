// The body of the request for the way back (F08, section 9).
#include <doctest/doctest.h>

#include "ot3/update/back_order.h"

namespace {

using ot3::update::wants_extras_removed;

TEST_CASE("way back: our own settings go only if the request says exactly that") {
    for (const char* body :
         {R"({"removeExtras":true})", R"( { "other" : [1, {"a": null}], "removeExtras" : true } )"}) {
        CAPTURE(body);
        CHECK(wants_extras_removed(body) == true);
    }
    for (const char* body :
         {"", "{}", R"({"removeExtras":false})", R"({"removeExtras":1})", R"({"removeExtras":"true"})",
          R"({"removeExtras":null})", R"({"removeextras":true})", R"({"a":{"removeExtras":true}})"}) {
        CAPTURE(body);
        CHECK(wants_extras_removed(body) == false);
    }
}

TEST_CASE("way back: a body that is not a JSON object is refused") {
    for (const char* body :
         {"true", "[]", "{", R"({"removeExtras":true)", R"({"removeExtras":tru})", "removeExtras=1", " "}) {
        CAPTURE(body);
        CHECK_FALSE(wants_extras_removed(body).has_value());
    }
}

}  // namespace
