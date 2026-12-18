#include <doctest.h>

#include <optional>
#include <string>
#include <vector>

#include "finroute/service.hpp"
#include "test_support.hpp"

using finroute::CurrencyTotal;
using finroute::InstructionBatch;
using finroute::Rail;
using finroute::RailCatalog;
using finroute::RailUsage;
using finroute::RejectReason;
using finroute::RejectedInstruction;
using finroute::RouteDecision;
using finroute::RoutingEngine;
using finroute::RoutingReport;
using namespace finroute_test;

namespace {

std::vector<std::string> route_labels(const RoutingReport& report) {
    std::vector<std::string> labels;
    for (const RouteDecision& decision : report.routes) {
        labels.push_back(decision.instruction.instructionId + ":" + decision.rail.id);
    }
    return labels;
}

}  // namespace

TEST_CASE("routing selects the cheapest rail and reports usage and summary") {
    const Rail cheap = rail("ALPHA", "EUR", 5, 0, 5, 100, 100, 100'000, 5000, 1, true);
    const Rail expensive = rail("BETA", "EUR", 20, 0, 20, 100, 100, 100'000, 0, 1, true);
    const RoutingReport report = RoutingEngine{}.route(
            RailCatalog{{expensive, cheap}},
            batch({instruction(2, "INS-1", "CLI-1", "EUR", 2500, 1)}));

    REQUIRE_EQ(report.routes.size(), 1U);
    CHECK_EQ(report.routes[0].rail.id, "ALPHA");
    CHECK_EQ(report.routes[0].feeMinor, 5);
    CHECK(report.rejects.empty());
    REQUIRE_EQ(report.railUsage.size(), 1U);
    CHECK_EQ(report.railUsage[0].railId, "ALPHA");
    CHECK_EQ(report.railUsage[0].railName, "Rail ALPHA");
    CHECK_EQ(report.railUsage[0].currency, "EUR");
    CHECK_EQ(report.railUsage[0].routedCount, 1);
    CHECK_EQ(report.railUsage[0].amountMinor, 2500);
    CHECK_EQ(report.railUsage[0].feeMinor, 5);
    REQUIRE(report.railUsage[0].remainingCapacityMinor.has_value());
    CHECK_EQ(*report.railUsage[0].remainingCapacityMinor, 2500);
    CHECK_EQ(report.summary.routedCount, 1);
    CHECK_EQ(report.summary.rejectedCount, 0);
    REQUIRE_EQ(report.summary.totalsByCurrency.size(), 1U);
    CHECK_EQ(report.summary.totalsByCurrency[0].currency, "EUR");
    CHECK_EQ(report.summary.totalsByCurrency[0].routedCount, 1);
    CHECK_EQ(report.summary.totalsByCurrency[0].amountMinor, 2500);
    CHECK_EQ(report.summary.totalsByCurrency[0].feeMinor, 5);
}

TEST_CASE("routing breaks fee ties by settlement then rail id") {
    const Rail slow = rail("A-SLOW", "USD", 120, 0, 120, 120, 1, 1'000'000, 0, 720, true);
    const Rail fastZ = rail("Z-FAST", "USD", 120, 0, 120, 120, 1, 1'000'000, 0, 30, true);
    const Rail fastA = rail("B-FAST", "USD", 120, 0, 120, 120, 1, 1'000'000, 0, 30, true);
    const auto payment = batch({instruction(2, "INS-1", "CLI-1", "USD", 1000, 1)});

    const RoutingReport settlementTie = RoutingEngine{}.route(RailCatalog{{slow, fastZ}}, payment);
    const RoutingReport idTie = RoutingEngine{}.route(RailCatalog{{fastZ, fastA}}, payment);
    CHECK_EQ(settlementTie.routes[0].rail.id, "Z-FAST");
    CHECK_EQ(idTie.routes[0].rail.id, "B-FAST");
}

TEST_CASE("routing ignores inactive rails, other currencies and amounts outside limits") {
    const Rail inactive = rail("AAA-OFF", "EUR", 1, 0, 1, 1, 1, 1'000'000, 0, 1, false);
    const Rail otherCurrency = rail("BBB-GBP", "GBP", 1, 0, 1, 1, 1, 1'000'000, 0, 1, true);
    const Rail tooLow = rail("CCC-HIGH", "EUR", 1, 0, 1, 1, 10'000, 1'000'000, 0, 1, true);
    const Rail tooHigh = rail("DDD-LOW", "EUR", 1, 0, 1, 1, 1, 50, 0, 1, true);
    const Rail usable = rail("EEE-OK", "EUR", 50, 0, 50, 50, 100, 10'000, 0, 1, true);

    const RoutingReport report = RoutingEngine{}.route(
            RailCatalog{{inactive, otherCurrency, tooLow, tooHigh, usable}},
            batch({instruction(2, "INS-LOW", "CLI-1", "EUR", 100, 1),
                   instruction(3, "INS-HIGH", "CLI-1", "EUR", 5000, 1),
                   instruction(4, "INS-MISS", "CLI-1", "JPY", 5000, 1)}));

    CHECK_EQ(route_labels(report), std::vector<std::string>({"INS-HIGH:EEE-OK", "INS-LOW:EEE-OK"}));
    REQUIRE_EQ(report.rejects.size(), 1U);
    CHECK_EQ(report.rejects[0].line, 4);
    CHECK_EQ(report.rejects[0].instructionId, "INS-MISS");
    CHECK(report.rejects[0].reason == RejectReason::NO_ELIGIBLE_RAIL);
    REQUIRE_EQ(report.railUsage.size(), 1U);
    CHECK_EQ(report.railUsage[0].railId, "EEE-OK");
    CHECK_FALSE(report.railUsage[0].remainingCapacityMinor.has_value());
}

TEST_CASE("routing processes priority then id and consumes capacity in that order") {
    const Rail limited = rail("LIMITED", "EUR", 1, 0, 1, 1, 100, 10'000, 5000, 1, true);
    const Rail fallback = rail("FALLBACK", "EUR", 90, 0, 90, 90, 100, 10'000, 0, 1, true);

    const RoutingReport report = RoutingEngine{}.route(
            RailCatalog{{limited, fallback}},
            batch({instruction(2, "INS-B", "CLI-1", "EUR", 2500, 2),
                   instruction(3, "INS-A", "CLI-2", "EUR", 3000, 1),
                   instruction(4, "INS-C", "CLI-3", "EUR", 1000, 2)}));

    CHECK_EQ(route_labels(report), std::vector<std::string>({"INS-A:LIMITED", "INS-B:FALLBACK", "INS-C:LIMITED"}));
    REQUIRE_EQ(report.railUsage.size(), 2U);
    CHECK_EQ(report.railUsage[0].railId, "FALLBACK");
    CHECK_EQ(report.railUsage[0].routedCount, 1);
    CHECK_EQ(report.railUsage[0].amountMinor, 2500);
    CHECK_EQ(report.railUsage[0].feeMinor, 90);
    CHECK_FALSE(report.railUsage[0].remainingCapacityMinor.has_value());
    CHECK_EQ(report.railUsage[1].railId, "LIMITED");
    CHECK_EQ(report.railUsage[1].routedCount, 2);
    CHECK_EQ(report.railUsage[1].amountMinor, 4000);
    CHECK_EQ(report.railUsage[1].feeMinor, 2);
    REQUIRE(report.railUsage[1].remainingCapacityMinor.has_value());
    CHECK_EQ(*report.railUsage[1].remainingCapacityMinor, 1000);
}

TEST_CASE("routing rejects when capacity is exhausted") {
    const Rail limited = rail("LIMITED", "EUR", 1, 0, 1, 1, 100, 10'000, 1000, 1, true);
    const RoutingReport report = RoutingEngine{}.route(
            RailCatalog{{limited}},
            batch({instruction(2, "INS-1", "CLI-1", "EUR", 1000, 1),
                   instruction(3, "INS-2", "CLI-1", "EUR", 100, 2)}));

    CHECK_EQ(report.routes.size(), 1U);
    REQUIRE_EQ(report.rejects.size(), 1U);
    CHECK_EQ(report.rejects[0].line, 3);
    CHECK_EQ(report.rejects[0].instructionId, "INS-2");
    CHECK(report.rejects[0].reason == RejectReason::NO_ELIGIBLE_RAIL);
    REQUIRE(report.railUsage[0].remainingCapacityMinor.has_value());
    CHECK_EQ(*report.railUsage[0].remainingCapacityMinor, 0);
    CHECK_EQ(report.summary.routedCount, 1);
    CHECK_EQ(report.summary.rejectedCount, 1);
}

TEST_CASE("routing keeps earlier rejects and sorts all rejects by line") {
    const Rail eur = rail("EUR-RAIL", "EUR", 5, 0, 5, 5, 100, 10'000, 0, 1, true);
    InstructionBatch input = batch({instruction(3, "INS-OK", "CLI-1", "EUR", 1000, 1),
                                    instruction(5, "INS-NORAIL", "CLI-1", "JPY", 1000, 1)});
    input.rejected = {RejectedInstruction{6, "INS-DUP", RejectReason::DUPLICATE_INSTRUCTION_ID},
                      RejectedInstruction{2, "INS-BAD", RejectReason::INVALID_AMOUNT}};

    const RoutingReport report = RoutingEngine{}.route(RailCatalog{{eur}}, input);
    REQUIRE_EQ(report.rejects.size(), 3U);
    CHECK_EQ(report.rejects[0].line, 2);
    CHECK_EQ(report.rejects[1].line, 5);
    CHECK_EQ(report.rejects[2].line, 6);
    CHECK_EQ(report.rejects[2].instructionId, "INS-DUP");
    CHECK(report.rejects[2].reason == RejectReason::DUPLICATE_INSTRUCTION_ID);
    CHECK_EQ(report.summary.routedCount, 1);
    CHECK_EQ(report.summary.rejectedCount, 3);
}

TEST_CASE("routing aggregates multiple currencies and rails in sorted order") {
    const Rail eur = rail("EUR-RAIL", "EUR", 5, 0, 5, 5, 100, 10'000, 0, 1, true);
    const Rail gbp = rail("GBP-RAIL", "GBP", 7, 0, 7, 7, 100, 10'000, 0, 1, true);
    const Rail usd = rail("USD-RAIL", "USD", 9, 0, 9, 9, 100, 10'000, 0, 1, true);

    const RoutingReport report = RoutingEngine{}.route(
            RailCatalog{{usd, eur, gbp}},
            batch({instruction(2, "INS-1", "CLI-1", "USD", 100, 1),
                   instruction(3, "INS-2", "CLI-1", "EUR", 200, 1),
                   instruction(4, "INS-3", "CLI-1", "USD", 300, 1),
                   instruction(5, "INS-4", "CLI-1", "GBP", 400, 1)}));

    REQUIRE_EQ(report.summary.totalsByCurrency.size(), 3U);
    CHECK_EQ(report.summary.totalsByCurrency[0].currency, "EUR");
    CHECK_EQ(report.summary.totalsByCurrency[0].amountMinor, 200);
    CHECK_EQ(report.summary.totalsByCurrency[1].currency, "GBP");
    CHECK_EQ(report.summary.totalsByCurrency[1].feeMinor, 7);
    CHECK_EQ(report.summary.totalsByCurrency[2].currency, "USD");
    CHECK_EQ(report.summary.totalsByCurrency[2].routedCount, 2);
    CHECK_EQ(report.summary.totalsByCurrency[2].amountMinor, 400);
    CHECK_EQ(report.summary.totalsByCurrency[2].feeMinor, 18);
    REQUIRE_EQ(report.railUsage.size(), 3U);
    CHECK_EQ(report.railUsage[0].railId, "EUR-RAIL");
    CHECK_EQ(report.railUsage[1].railId, "GBP-RAIL");
    CHECK_EQ(report.railUsage[2].railId, "USD-RAIL");
}

TEST_CASE("routing returns an empty report for empty input") {
    const Rail eur = rail("EUR-RAIL", "EUR", 5, 0, 5, 5, 100, 10'000, 0, 1, true);
    const RoutingReport report = RoutingEngine{}.route(RailCatalog{{eur}}, InstructionBatch{});
    CHECK(report.routes.empty());
    CHECK(report.rejects.empty());
    CHECK(report.railUsage.empty());
    CHECK_EQ(report.summary.routedCount, 0);
    CHECK_EQ(report.summary.rejectedCount, 0);
    CHECK(report.summary.totalsByCurrency.empty());
}
