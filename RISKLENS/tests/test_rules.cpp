#include <doctest.h>

#include <string>
#include <vector>

#include "risklens/rules.hpp"

using risklens::CustomerHistory;
using risklens::Decision;
using risklens::EvaluationRequest;
using risklens::RiskRuleEngine;
using risklens::RuleEvaluation;
using risklens::RuleSettings;

namespace {

EvaluationRequest payment(std::int64_t amountMinor, const std::string& currency, const std::string& cardCountry,
                          const std::string& ipCountry) {
    return EvaluationRequest{"CUST-1", "MER-1", amountMinor, currency, cardCountry, ipCountry};
}

CustomerHistory history(std::int64_t total, std::int64_t velocityWindow, std::int64_t declines) {
    return CustomerHistory{total, velocityWindow, declines};
}

std::vector<std::string> codes(const RuleEvaluation& evaluation) {
    std::vector<std::string> result;
    for (const auto& hit : evaluation.hits) {
        result.push_back(hit.code);
    }
    return result;
}

}  // namespace

TEST_CASE("rule engine returns ALLOW with no hits for known low-value domestic payment") {
    const RuleEvaluation result = RiskRuleEngine(RuleSettings{}).evaluate(payment(2500, "EUR", "DE", "DE"),
                                                                           history(2, 1, 0));
    CHECK_EQ(result.rawScore, 0);
    CHECK_EQ(result.score, 0);
    CHECK(result.decision == Decision::ALLOW);
    CHECK(result.hits.empty());
}

TEST_CASE("rule engine hits HIGH_AMOUNT at the inclusive threshold") {
    const RiskRuleEngine engine{RuleSettings{}};
    const RuleEvaluation atThreshold = engine.evaluate(payment(100'000, "EUR", "DE", "DE"), history(1, 0, 0));
    const RuleEvaluation below = engine.evaluate(payment(99'999, "EUR", "DE", "DE"), history(1, 0, 0));

    REQUIRE_EQ(atThreshold.hits.size(), 1U);
    CHECK_EQ(atThreshold.hits[0].code, "HIGH_AMOUNT");
    CHECK_EQ(atThreshold.hits[0].points, 30);
    CHECK_EQ(atThreshold.hits[0].description, "Amount 100000 is at or above the high-amount threshold 100000.");
    CHECK_EQ(atThreshold.score, 30);
    CHECK(atThreshold.decision == Decision::REVIEW);
    CHECK(below.hits.empty());
    CHECK(below.decision == Decision::ALLOW);
}

TEST_CASE("rule engine hits CROSS_BORDER when card and IP countries differ") {
    const RuleEvaluation result = RiskRuleEngine(RuleSettings{}).evaluate(payment(2500, "EUR", "DE", "FR"),
                                                                          history(1, 0, 0));
    REQUIRE_EQ(result.hits.size(), 1U);
    CHECK_EQ(result.hits[0].code, "CROSS_BORDER");
    CHECK_EQ(result.hits[0].points, 20);
    CHECK_EQ(result.hits[0].description, "Card country DE differs from IP country FR.");
    CHECK_EQ(result.score, 20);
    CHECK(result.decision == Decision::ALLOW);
}

TEST_CASE("rule engine hits NEW_CUSTOMER_HIGH_AMOUNT only without prior evaluations and at threshold") {
    const RiskRuleEngine engine{RuleSettings{}};
    const RuleEvaluation firstTime = engine.evaluate(payment(50'000, "EUR", "DE", "DE"), history(0, 0, 0));
    const RuleEvaluation belowThreshold = engine.evaluate(payment(49'999, "EUR", "DE", "DE"), history(0, 0, 0));
    const RuleEvaluation returning = engine.evaluate(payment(50'000, "EUR", "DE", "DE"), history(1, 0, 0));

    REQUIRE_EQ(firstTime.hits.size(), 1U);
    CHECK_EQ(firstTime.hits[0].code, "NEW_CUSTOMER_HIGH_AMOUNT");
    CHECK_EQ(firstTime.hits[0].points, 25);
    CHECK_EQ(firstTime.hits[0].description, "No prior evaluations for customer and amount 50000 is at or above 50000.");
    CHECK(belowThreshold.hits.empty());
    CHECK(returning.hits.empty());
}

TEST_CASE("rule engine hits VELOCITY_24H at threshold and reports the window") {
    const RiskRuleEngine engine{RuleSettings{}};
    const RuleEvaluation atThreshold = engine.evaluate(payment(1000, "EUR", "DE", "DE"), history(10, 3, 0));
    const RuleEvaluation below = engine.evaluate(payment(1000, "EUR", "DE", "DE"), history(2, 2, 0));

    REQUIRE_EQ(atThreshold.hits.size(), 1U);
    CHECK_EQ(atThreshold.hits[0].code, "VELOCITY_24H");
    CHECK_EQ(atThreshold.hits[0].points, 20);
    CHECK_EQ(atThreshold.hits[0].description, "Customer has 3 prior evaluations within PT24H (threshold 3).");
    CHECK(below.hits.empty());
}

TEST_CASE("rule engine hits PRIOR_DECLINE_24H and keeps fixed rule ordering") {
    const RiskRuleEngine engine{RuleSettings{}};
    const RuleEvaluation withDecline = engine.evaluate(payment(1000, "EUR", "DE", "FR"), history(2, 1, 1));
    const RuleEvaluation withoutDecline = engine.evaluate(payment(1000, "EUR", "DE", "FR"), history(2, 1, 0));

    CHECK_EQ(codes(withDecline), std::vector<std::string>{"CROSS_BORDER", "PRIOR_DECLINE_24H"});
    CHECK_EQ(withDecline.hits[1].points, 15);
    CHECK_EQ(withDecline.hits[1].description, "Customer has 1 prior DECLINE evaluations within PT24H (threshold 1).");
    CHECK_EQ(withDecline.rawScore, 35);
    CHECK(withDecline.decision == Decision::REVIEW);
    CHECK_EQ(codes(withoutDecline), std::vector<std::string>{"CROSS_BORDER"});
}

TEST_CASE("rule engine caps the score at one hundred after summing every rule") {
    const RuleEvaluation result = RiskRuleEngine(RuleSettings{}).evaluate(payment(150'000, "USD", "US", "NG"),
                                                                          history(0, 3, 1));
    CHECK_EQ(codes(result), (std::vector<std::string>{"HIGH_AMOUNT", "CROSS_BORDER", "NEW_CUSTOMER_HIGH_AMOUNT",
                                                      "VELOCITY_24H", "PRIOR_DECLINE_24H"}));
    CHECK_EQ(result.rawScore, 110);
    CHECK_EQ(result.score, 100);
    CHECK(result.decision == Decision::DECLINE);
}

TEST_CASE("rule engine applies configured points, thresholds and windows") {
    RuleSettings rules;
    rules.highAmountThresholdMinor = 200'000;
    rules.highAmountPoints = 40;
    rules.crossBorderPoints = 10;
    rules.newCustomerAmountThresholdMinor = 80'000;
    rules.newCustomerPoints = 5;
    rules.velocityPriorCountThreshold = 2;
    rules.velocityWindowSeconds = 1800;
    rules.velocityPoints = 15;
    rules.priorDeclineCountThreshold = 2;
    rules.priorDeclineWindowSeconds = 6 * 3600;
    rules.priorDeclinePoints = 50;
    rules.reviewThreshold = 25;
    rules.declineThreshold = 90;
    const RiskRuleEngine engine{rules};

    const RuleEvaluation belowHigh = engine.evaluate(payment(199'999, "EUR", "DE", "DE"), history(1, 0, 0));
    const RuleEvaluation configured = engine.evaluate(payment(200'000, "EUR", "DE", "FR"), history(1, 2, 1));
    const RuleEvaluation decline = engine.evaluate(payment(200'000, "USD", "US", "NG"), history(1, 2, 2));

    CHECK(belowHigh.hits.empty());
    CHECK_EQ(belowHigh.score, 0);
    CHECK_EQ(codes(configured), (std::vector<std::string>{"HIGH_AMOUNT", "CROSS_BORDER", "VELOCITY_24H"}));
    CHECK_EQ(configured.rawScore, 65);
    CHECK(configured.decision == Decision::REVIEW);
    CHECK(configured.hits[0].description.find("threshold 200000") != std::string::npos);
    CHECK_EQ(codes(decline), (std::vector<std::string>{"HIGH_AMOUNT", "CROSS_BORDER", "VELOCITY_24H",
                                                       "PRIOR_DECLINE_24H"}));
    CHECK(decline.hits[2].description.find("PT30M") != std::string::npos);
    CHECK(decline.hits[2].description.find("threshold 2") != std::string::npos);
    CHECK(decline.hits[3].description.find("PT6H") != std::string::npos);
    CHECK(decline.hits[3].description.find("threshold 2") != std::string::npos);
    CHECK_EQ(decline.rawScore, 115);
    CHECK_EQ(decline.score, 100);
    CHECK(decline.decision == Decision::DECLINE);
}

TEST_CASE("rule engine uses a custom new-customer threshold and combines with cross-border for review") {
    RuleSettings rules;
    rules.newCustomerAmountThresholdMinor = 10'000;
    const RuleEvaluation result = RiskRuleEngine(rules).evaluate(payment(10'000, "EUR", "DE", "FR"), history(0, 0, 0));
    CHECK_EQ(codes(result), (std::vector<std::string>{"CROSS_BORDER", "NEW_CUSTOMER_HIGH_AMOUNT"}));
    CHECK_EQ(result.score, 45);
    CHECK(result.decision == Decision::REVIEW);
}

TEST_CASE("rule engine decision boundaries match review and decline thresholds exactly") {
    RuleSettings reviewAt30;
    reviewAt30.crossBorderPoints = 30;
    RuleSettings belowReview;
    belowReview.crossBorderPoints = 29;
    RuleSettings declineAt70;
    declineAt70.highAmountPoints = 70;
    RuleSettings belowDecline;
    belowDecline.highAmountPoints = 69;

    const RuleEvaluation exactlyReview = RiskRuleEngine(reviewAt30).evaluate(payment(1000, "EUR", "DE", "FR"),
                                                                            history(1, 0, 0));
    const RuleEvaluation justBelowReview = RiskRuleEngine(belowReview).evaluate(payment(1000, "EUR", "DE", "FR"),
                                                                               history(1, 0, 0));
    const RuleEvaluation exactlyDecline = RiskRuleEngine(declineAt70).evaluate(payment(100'000, "EUR", "DE", "DE"),
                                                                              history(1, 0, 0));
    const RuleEvaluation justBelowDecline = RiskRuleEngine(belowDecline).evaluate(payment(100'000, "EUR", "DE", "DE"),
                                                                                 history(1, 0, 0));

    CHECK(exactlyReview.decision == Decision::REVIEW);
    CHECK_EQ(exactlyReview.score, 30);
    CHECK(justBelowReview.decision == Decision::ALLOW);
    CHECK(exactlyDecline.decision == Decision::DECLINE);
    CHECK_EQ(exactlyDecline.score, 70);
    CHECK(justBelowDecline.decision == Decision::REVIEW);
    CHECK_EQ(justBelowDecline.score, 69);
}

TEST_CASE("decision conversion round-trips and rejects unknown labels") {
    CHECK_EQ(risklens::to_string(Decision::ALLOW), "ALLOW");
    CHECK_EQ(risklens::to_string(Decision::REVIEW), "REVIEW");
    CHECK_EQ(risklens::to_string(Decision::DECLINE), "DECLINE");
    CHECK(risklens::parse_decision("ALLOW") == Decision::ALLOW);
    CHECK(risklens::parse_decision("REVIEW") == Decision::REVIEW);
    CHECK(risklens::parse_decision("DECLINE") == Decision::DECLINE);
    CHECK_FALSE(risklens::parse_decision("allow").has_value());
    CHECK_FALSE(risklens::parse_decision("").has_value());
}
