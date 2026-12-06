#include <clocale>

#include "json.hpp"
#include "test.hpp"

using namespace onlooker;

TEST(json, reads_a_control_message) {
    json::Value v;
    CHECK(json::parse(R"( {"t":"pose","pt":225208.84620,"p":[-0.00646,0.01526,-4.13e-2],"ok":true,"no":null} )", v));
    CHECK(v.find("t") && v.find("t")->string == "pose");
    CHECK_NEAR(v.find("pt")->number, 225208.84620, 1e-9);
    CHECK(v.find("p")->array.size() == 3);
    CHECK_NEAR(v.find("p")->array[2].number, -0.0413, 1e-15);
    CHECK(v.find("ok")->boolean);
    CHECK(v.find("no")->type == json::Value::Type::Null);
    CHECK(v.find("missing") == nullptr);
}

TEST(json, refuses_malformed_text) {
    json::Value v;
    CHECK(!json::parse("", v));
    CHECK(!json::parse("{", v));
    CHECK(!json::parse("{\"a\":1,}", v));
    CHECK(!json::parse("{\"a\" 1}", v));
    CHECK(!json::parse("[1 2]", v));
    CHECK(!json::parse("01", v) || v.number == 1);   // leading zeros are tolerated
    CHECK(!json::parse("1.", v));
    CHECK(!json::parse("-", v));
    CHECK(!json::parse("{\"a\":1} x", v));
    CHECK(!json::parse("\"\\x\"", v));
    CHECK(!json::parse("\"open", v));
    std::string deep(200, '[');
    CHECK(!json::parse(deep, v));
}

TEST(json, strings_and_escapes) {
    json::Value v;
    CHECK(json::parse(R"("a\"b\\c\n\u00e9\ud83d\ude00")", v));
    CHECK(v.string == "a\"b\\c\n\xc3\xa9\xf0\x9f\x98\x80");
    std::string out;
    json::append_string(out, "iPhone \"16,1\"\n\x01");
    CHECK(out == "\"iPhone \\\"16,1\\\"\\n\\u0001\"");
}

TEST(json, numbers_ignore_the_locale) {
    // A decimal comma in the C locale must not leak into the wire format.
    const char* old = std::setlocale(LC_NUMERIC, nullptr);
    std::string saved = old ? old : "C";
    bool switched = std::setlocale(LC_NUMERIC, "de_DE.UTF-8") != nullptr;
    std::string out;
    json::append_number(out, 1.5, 5);
    out += ' ';
    json::append_number(out, 0.1);
    double x = 0;
    bool read = json::parse_number("2.25", x);
    std::setlocale(LC_NUMERIC, saved.c_str());
    CHECK(out == "1.50000 0.1");
    CHECK(read && x == 2.25);
    if (!switched) std::printf("    (no German locale on this machine; checked in the C locale only)\n");
}

TEST(json, shortest_numbers_read_back_exactly) {
    for (double d : {225208.88293812503, 0.1, -35.83273, 1e-7, 13.4364}) {
        std::string s;
        json::append_number(s, d);
        double back = 0;
        CHECK(json::parse_number(s, back) && back == d);
    }
}
