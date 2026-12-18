#include <doctest.h>

#include <cstdint>
#include <limits>
#include <stdexcept>

#include "finroute/service.hpp"
#include "test_support.hpp"

using finroute_test::rail;

TEST_CASE("fee calculator adds fixed and variable with half-up rounding") {
    const auto eu = rail("EU-INSTANT", "EUR", 5, 10, 5, 100, 100, 200'000, 5000, 1, true);
    CHECK_EQ(finroute::FeeCalculator::calculate(eu, 2500), 8);
    CHECK_EQ(finroute::FeeCalculator::calculate(eu, 2499), 7);
    CHECK_EQ(finroute::FeeCalculator::calculate(eu, 2000), 7);
}

TEST_CASE("fee calculator rounds exact halves up") {
    const auto half = rail("HALF", "EUR", 0, 5, 0, 1000, 1, 1'000'000, 0, 1, true);
    CHECK_EQ(finroute::FeeCalculator::calculate(half, 1000), 1);
    CHECK_EQ(finroute::FeeCalculator::calculate(half, 999), 0);
}

TEST_CASE("fee calculator applies minimum and maximum clamps") {
    const auto floorRail = rail("FLOOR", "EUR", 0, 0, 15, 50, 1, 1'000'000, 0, 1, true);
    const auto capRail = rail("CAP", "EUR", 10, 5000, 0, 500, 1, 1'000'000, 0, 1, true);
    CHECK_EQ(finroute::FeeCalculator::calculate(floorRail, 10'000), 15);
    CHECK_EQ(finroute::FeeCalculator::calculate(capRail, 10'000), 500);
}

TEST_CASE("fee calculator with zero bps is fixed fee only") {
    const auto wire = rail("US-WIRE", "USD", 120, 0, 120, 120, 100, 99'999'999, 0, 30, true);
    CHECK_EQ(finroute::FeeCalculator::calculate(wire, 123'456), 120);
}

TEST_CASE("fee calculator rejects non-positive amounts and overflow") {
    const auto core = rail("EU-CORE", "EUR", 25, 1, 25, 200, 100, 5'000'000, 0, 240, true);
    CHECK_THROWS_WITH_AS(finroute::FeeCalculator::calculate(core, 0), "amountMinor must be positive",
                         std::invalid_argument);
    CHECK_THROWS_AS(finroute::FeeCalculator::calculate(core, -1), std::invalid_argument);

    const auto huge = rail("HUGE", "EUR", 0, 10'000, 0, 1'000'000, 1, 1'000'000, 0, 1, true);
    CHECK_THROWS_AS(finroute::FeeCalculator::calculate(huge, std::numeric_limits<std::int64_t>::max()),
                    std::overflow_error);

    const auto negativeBps = rail("NEG", "EUR", 0, -1, 0, 100, 1, 1000, 0, 1, true);
    CHECK_THROWS_AS(finroute::FeeCalculator::calculate(negativeBps, 100), std::overflow_error);

    const auto fixedOverflow = rail("FIXOV", "EUR", std::numeric_limits<std::int64_t>::max(), 10, 0,
                                    std::numeric_limits<std::int64_t>::max(), 1, 1000, 0, 1, true);
    CHECK_THROWS_AS(finroute::FeeCalculator::calculate(fixedOverflow, 1000), std::overflow_error);
}
