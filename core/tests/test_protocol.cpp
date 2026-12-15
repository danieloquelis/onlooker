// Control messages and the pairing URL, against PROTOCOL.md version 0.

#include <cstring>
#include <string>

#include "onlooker/onlooker.h"
#include "test.hpp"

namespace {

onlooker_status decode(const std::string& text, onlooker_message& m) {
    return onlooker_message_decode(text.data(), text.size(), &m);
}

}  // namespace

TEST(protocol, pose_is_decoded_as_sent) {
    // A real line from take1.jsonl, with the headset's arrival time on it.
    onlooker_message m;
    CHECK(decode(R"({"t":"pose","pt":225208.84620,"p":[-0.00646,0.01526,-0.04130],)"
                 R"("q":[-0.113457,-0.068528,-0.699324,0.702408],"s":2,"e":12,"k":0,"hr":13.60465})",
                 m) == ONLOOKER_OK);
    CHECK(m.type == ONLOOKER_MESSAGE_POSE);
    CHECK_NEAR(m.pt, 225208.84620, 1e-9);
    // PROTOCOL.md, "Coordinates": the wire's convention is the core's.
    CHECK_NEAR(m.position[0], -0.00646, 1e-7);
    CHECK_NEAR(m.position[1], 0.01526, 1e-7);
    CHECK_NEAR(m.position[2], -0.04130, 1e-7);
    CHECK_NEAR(m.rotation[0], -0.113457, 1e-7);
    CHECK_NEAR(m.rotation[1], -0.068528, 1e-7);
    CHECK_NEAR(m.rotation[2], -0.699324, 1e-7);
    CHECK_NEAR(m.rotation[3], 0.702408, 1e-7);
    CHECK(m.state == 2 && m.epoch == 12 && m.key == 0);
}

TEST(protocol, info_lever_in_metres) {
    onlooker_message m;
    CHECK(decode(R"({"t":"info","model":"iPhone16,1","qrMM":50.0,"lever":[47.0, -21.0, 8.0],)"
                 R"("intr":[1331.4783, 1331.4783, 956.9569, 720.78467, 1920.0, 1440.0],"pt":225208.88293812503})",
                 m) == ONLOOKER_OK);
    CHECK(m.type == ONLOOKER_MESSAGE_INFO);
    CHECK(std::strcmp(m.model, "iPhone16,1") == 0);
    CHECK_NEAR(m.qr_mm, 50, 0);
    CHECK(m.has_lever && m.has_intr);
    CHECK_NEAR(m.lever[0], 0.047, 1e-7);
    CHECK_NEAR(m.lever[1], -0.021, 1e-7);
    CHECK_NEAR(m.lever[2], 0.008, 1e-7);
    CHECK_NEAR(m.intr[4], 1920, 0);
    CHECK_NEAR(m.pt, 225208.88293812503, 1e-9);

    // Before the first camera frame there is no intr.
    CHECK(decode(R"({"t":"info","model":"iPhone16,1","qrMM":50,"lever":[47,-21,8],"pt":1})", m) == ONLOOKER_OK);
    CHECK(m.has_lever && !m.has_intr);
}

TEST(protocol, ping_pong_hello) {
    onlooker_message m;
    CHECK(decode(R"({"t":"pong","id":0,"ts":13.4364,"pt":225208.88795591667,"hr":13.60464})", m) == ONLOOKER_OK);
    CHECK(m.type == ONLOOKER_MESSAGE_PONG && m.id == 0);
    CHECK_NEAR(m.ts, 13.4364, 1e-12);
    CHECK(decode(R"({"t":"ping","id":24,"ts":18.5})", m) == ONLOOKER_OK);
    CHECK(m.type == ONLOOKER_MESSAGE_PING && m.id == 24);
    CHECK(decode(R"({"t":"hello","reset":true})", m) == ONLOOKER_OK);
    CHECK(m.type == ONLOOKER_MESSAGE_HELLO && m.reset == 1);
    CHECK(decode(R"({"t":"hello"})", m) == ONLOOKER_OK);
    CHECK(m.reset == 0);
}

TEST(protocol, unknown_is_ignored_malformed_is_refused) {
    onlooker_message m;
    CHECK(decode(R"({"t":"bye"})", m) == ONLOOKER_NO_RESULT);              // a later version's message
    CHECK(decode(R"({"t":"hello","v":1,"k":"abc"})", m) == ONLOOKER_OK);  // unknown fields
    CHECK(decode(R"({"t":"pose","pt":1,"p":[0,0],"q":[0,0,0,1]})", m) == ONLOOKER_ERROR_FORMAT);
    CHECK(decode(R"({"t":"pose","p":[0,0,0],"q":[0,0,0,1]})", m) == ONLOOKER_ERROR_FORMAT);
    CHECK(decode(R"({"t":"pose","pt":1,"p":[0,0,0],"q":[0,0,0,1],"s":1.5})", m) == ONLOOKER_ERROR_FORMAT);
    CHECK(decode(R"({"t":"ping","ts":1})", m) == ONLOOKER_ERROR_FORMAT);
    CHECK(decode(R"({"id":1})", m) == ONLOOKER_ERROR_FORMAT);
    CHECK(decode(R"([1,2])", m) == ONLOOKER_ERROR_FORMAT);
    CHECK(decode("{\"t\":\"pose\"", m) == ONLOOKER_ERROR_FORMAT);
    CHECK(onlooker_message_decode(nullptr, 0, &m) == ONLOOKER_ERROR_ARGUMENT);
}

TEST(protocol, encoders_round_trip) {
    char b[512];
    size_t n = 0;
    onlooker_message m;

    CHECK(onlooker_encode_hello(1, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(std::string(b) == R"({"t":"hello","reset":true})" && n == std::strlen(b));
    CHECK(onlooker_encode_ping(3, 13.4364, -1, 0, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(std::string(b) == R"({"t":"ping","id":3,"ts":13.43640})");
    CHECK(onlooker_message_decode(b, n, &m) == ONLOOKER_OK && !m.has_pairing);
    CHECK(onlooker_encode_ping(4, 13.6, ONLOOKER_PAIRING_LOCKED, 2, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(std::string(b) == R"({"t":"ping","id":4,"ts":13.60000,"pa":2,"pn":2})");
    CHECK(onlooker_message_decode(b, n, &m) == ONLOOKER_OK);
    CHECK(m.has_pairing && m.pairing == ONLOOKER_PAIRING_LOCKED && m.pairings == 2);
    // A pairing state this version does not know is ignored, not an error.
    const char* later = R"({"t":"ping","id":5,"ts":1,"pa":7,"pn":1})";
    CHECK(onlooker_message_decode(later, std::strlen(later), &m) == ONLOOKER_OK && !m.has_pairing);
    CHECK(onlooker_encode_ping(4, 1, 3, 0, b, sizeof b, &n) == ONLOOKER_ERROR_ARGUMENT);

    // What the phone writes is what the headset reads.
    float p[3] = {-0.00646f, 0.01526f, -0.0413f}, q[4] = {-0.113457f, -0.068528f, -0.699324f, 0.702408f};
    CHECK(onlooker_encode_pose(225208.8462, p, q, 2, 12, 1, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(std::string(b) ==
          R"({"t":"pose","pt":225208.84620,"p":[-0.00646,0.01526,-0.04130],"q":[-0.113457,-0.068528,-0.699324,0.702408],"s":2,"e":12,"k":1})");
    CHECK(onlooker_message_decode(b, n, &m) == ONLOOKER_OK);
    CHECK_NEAR(m.position[2], -0.0413, 1e-7);
    CHECK_NEAR(m.rotation[0], -0.113457, 1e-7);
    CHECK(m.key == 1);

    float lever[3] = {47, -21, 8}, intr[6] = {1331.4783f, 1331.4783f, 956.9569f, 720.78467f, 1920, 1440};
    CHECK(onlooker_encode_info("iPhone16,1", 50, lever, intr, 0, 0, 0, 225208.88293812503, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(std::string(b) ==
          R"({"t":"info","model":"iPhone16,1","qrMM":50,"lever":[47,-21,8],"intr":[1331.4783,1331.4783,956.9569,720.78467,1920,1440],"pt":225208.88293812503})");
    CHECK(onlooker_encode_info("iPhone16,1", 50, lever, nullptr, 0, 0, 0, 1, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(onlooker_message_decode(b, n, &m) == ONLOOKER_OK && !m.has_intr && m.has_lever);
    // A phone that takes sound says so; one that does not leaves it out.
    CHECK(!m.sound);
    CHECK(onlooker_encode_info("iPhone16,1", 50, lever, nullptr, 1, 0, 0, 1, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(std::string(b) == R"({"t":"info","model":"iPhone16,1","qrMM":50,"lever":[47,-21,8],"snd":1,"pt":1})");
    CHECK(onlooker_message_decode(b, n, &m) == ONLOOKER_OK && m.sound == 1);
    const char* off = R"({"t":"info","model":"x","qrMM":50,"lever":[47,-21,8],"snd":0,"pt":1})";
    CHECK(onlooker_message_decode(off, std::strlen(off), &m) == ONLOOKER_OK && m.sound == 0);
    // The same for frames that carry distances.
    CHECK(!m.depth);
    CHECK(onlooker_encode_info("iPhone16,1", 50, lever, nullptr, 1, 1, 0, 1, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(std::string(b) == R"({"t":"info","model":"iPhone16,1","qrMM":50,"lever":[47,-21,8],"snd":1,"dep":1,"pt":1})");
    CHECK(onlooker_message_decode(b, n, &m) == ONLOOKER_OK && m.sound == 1 && m.depth == 1);
    CHECK(onlooker_encode_info("iPhone16,1", 50, lever, nullptr, 0, 1, 0, 1, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(onlooker_message_decode(b, n, &m) == ONLOOKER_OK && m.sound == 0 && m.depth == 1);
    // Without the hands the headset draws (PROTOCOL.md, `noh`): absent means with them.
    CHECK(!m.no_hands);
    CHECK(onlooker_encode_info("iPhone16,1", 50, lever, nullptr, 0, 0, 1, 1, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(std::string(b) == R"({"t":"info","model":"iPhone16,1","qrMM":50,"lever":[47,-21,8],"noh":1,"pt":1})");
    CHECK(onlooker_message_decode(b, n, &m) == ONLOOKER_OK && m.no_hands == 1 && m.depth == 0);

    // The ping's ts comes back exactly as sent.
    CHECK(onlooker_encode_pong(3, 13.4364, 225208.88795591667, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(onlooker_message_decode(b, n, &m) == ONLOOKER_OK);
    CHECK(m.ts == 13.4364 && m.pt == 225208.88795591667);
}

TEST(protocol, encoders_say_how_much_room_they_need) {
    char small[8];
    size_t n = 0;
    CHECK(onlooker_encode_hello(1, small, sizeof small, &n) == ONLOOKER_ERROR_BUFFER);
    CHECK(n == std::strlen(R"({"t":"hello","reset":true})") + 1);
    CHECK(onlooker_encode_hello(1, nullptr, 0, &n) == ONLOOKER_ERROR_BUFFER);
    char exact[27];
    CHECK(onlooker_encode_hello(1, exact, sizeof exact, &n) == ONLOOKER_OK);
}

TEST(protocol, pair_url) {
    onlooker_pair_info info;
    CHECK(onlooker_pair_url_parse("onlooker://pair?h=192.0.2.7&p=47800&k=abc123def456ghi7&s=50", &info) == ONLOOKER_OK);
    CHECK(std::strcmp(info.host, "192.0.2.7") == 0);
    CHECK(info.port == 47800);
    CHECK(std::strcmp(info.key, "abc123def456ghi7") == 0);
    CHECK_NEAR(info.size_mm, 50, 0);

    // The spike's debug link leaves out the key; defaults fill port and size.
    CHECK(onlooker_pair_url_parse("onlooker://pair?h=192.0.2.7", &info) == ONLOOKER_OK);
    CHECK(info.port == 47800 && info.key[0] == 0 && info.size_mm == 50);
    CHECK(onlooker_pair_url_parse("onlooker://pair?h=192.0.2.7&x=1&s=37.5", &info) == ONLOOKER_OK);
    CHECK_NEAR(info.size_mm, 37.5, 0);

    CHECK(onlooker_pair_url_parse("https://example.com/?h=1", &info) == ONLOOKER_ERROR_FORMAT);
    CHECK(onlooker_pair_url_parse("onlooker://pair?p=47800", &info) == ONLOOKER_ERROR_FORMAT);
    CHECK(onlooker_pair_url_parse("onlooker://pair?h=a&p=70000", &info) == ONLOOKER_ERROR_FORMAT);
    CHECK(onlooker_pair_url_parse("onlooker://pair?h=a&s=-1", &info) == ONLOOKER_ERROR_FORMAT);

    char b[128];
    size_t n = 0;
    CHECK(onlooker_pair_url_parse("onlooker://pair?h=192.0.2.7&p=47800&k=abc123def456ghi7&s=50", &info) == ONLOOKER_OK);
    CHECK(onlooker_pair_url_format(&info, b, sizeof b, &n) == ONLOOKER_OK);
    CHECK(std::string(b) == "onlooker://pair?h=192.0.2.7&p=47800&k=abc123def456ghi7&s=50");
}
