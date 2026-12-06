#include "clock.hpp"
#include "test.hpp"

using namespace onlooker;

TEST(clock, offset_from_the_quickest_round_trip) {
    ClockSync c;
    CHECK(!c.known());
    // Phone clock = headset clock + 1000. Ping at 10, pong arrives at 10.020
    // with the phone stamping it 1010.005 (asymmetric delay).
    c.add_pong(10.0, 1010.005, 10.020);
    CHECK(c.known());
    CHECK_NEAR(c.round_trip(), 0.020, 1e-12);
    CHECK_NEAR(c.offset(), 1010.005 - 10.010, 1e-9);
    // A quicker one wins.
    c.add_pong(11.0, 1011.0025, 11.005);
    CHECK_NEAR(c.round_trip(), 0.005, 1e-12);
    CHECK_NEAR(c.offset(), 1000.0, 1e-9);
    // A slower one does not.
    c.add_pong(12.0, 1012.05, 12.1);
    CHECK_NEAR(c.offset(), 1000.0, 1e-9);
}

TEST(clock, of_equals_the_oldest_wins) {
    ClockSync c;
    c.add_pong(1.0, 101.0, 1.004);
    c.add_pong(2.0, 202.0, 2.004);
    CHECK_NEAR(c.offset(), 101.0 - 1.002, 1e-9);
}

TEST(clock, old_pongs_are_forgotten) {
    // DESIGN.md: keep the last 30. The clocks drift, so a quick but old
    // round trip must not hold the offset for ever.
    ClockSync c;
    c.add_pong(0.0, 100.0005, 0.001);   // the quickest, offset 100
    for (int i = 1; i <= 29; i++) c.add_pong(i, i + 200.0 + 0.0025, i + 0.005);
    CHECK_NEAR(c.offset(), 100.0, 1e-9);
    c.add_pong(30, 30 + 200.0 + 0.0025, 30 + 0.005);   // the 31st pushes the first out
    CHECK_NEAR(c.offset(), 200.0, 1e-9);
}
