#include <doctest.h>

#include <sstream>
#include <string>

#include "risklens/config.hpp"
#include "risklens/demo.hpp"
#include "risklens/repository.hpp"
#include "risklens/service.hpp"
#include "test_support.hpp"

using risklens::DemoRunner;
using risklens::EvaluationService;
using risklens::EvaluationStore;
using risklens::RiskConfig;
using risklens::SequentialIdGenerator;

namespace {

std::string run_demo(const RiskConfig& config) {
    EvaluationStore store;
    SequentialIdGenerator ids;
    EvaluationService service(store, config, testsupport::base_millis, [&ids] { return ids.next(); });
    DemoRunner runner(service, store, config);
    std::ostringstream out;
    runner.run(out);
    return out.str();
}

bool contains(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

}  // namespace

TEST_CASE("demo runs the ten deterministic steps and prints health counts") {
    const std::string output = run_demo(RiskConfig{});

    CHECK(output.rfind("RISKLENS deterministic demo\n===========================\n", 0) == 0);
    CHECK(contains(output, "Profile: demo (web server disabled, in-memory store, "
                           "fixed clock 2026-01-15T10:00:00Z, sequential ids)\n\n"));
    CHECK(output.find('\r') == std::string::npos);

    CHECK(contains(output, "[01] allow: low-value domestic payment"));
    CHECK(contains(output, "-> 201 ALLOW   score=0   hits=none id=evl_000000000000000000000001\n"));
    CHECK(contains(output, "[02] velocity seed 1"));
    CHECK(contains(output, "-> 201 ALLOW   score=0   hits=none id=evl_000000000000000000000002\n"));
    CHECK(contains(output, "[03] velocity seed 2"));
    CHECK(contains(output, "-> 201 ALLOW   score=0   hits=none id=evl_000000000000000000000003\n"));
    CHECK(contains(output, "[04] velocity seed 3"));
    CHECK(contains(output, "-> 201 ALLOW   score=0   hits=none id=evl_000000000000000000000004\n"));
    CHECK(contains(output, "[05] velocity trigger: 4th payment in 24h window"));
    CHECK(contains(output, "-> 201 REVIEW  score=50  hits=HIGH_AMOUNT+VELOCITY_24H "
                           "id=evl_000000000000000000000005\n"));
    CHECK(contains(output, "[06] new customer + high amount + cross-border"));
    CHECK(contains(output, "-> 201 REVIEW  score=45  hits=CROSS_BORDER+NEW_CUSTOMER_HIGH_AMOUNT "
                           "id=evl_000000000000000000000006\n"));
    CHECK(contains(output, "[07] replay: same Idempotency-Key and payload"));
    CHECK(contains(output, "-> 200 REVIEW  score=45  hits=CROSS_BORDER+NEW_CUSTOMER_HIGH_AMOUNT "
                           "id=evl_000000000000000000000006 replayed=true\n"));
    CHECK(contains(output, "[08] reuse Idempotency-Key with different amount  -> 409 IDEMPOTENCY_KEY_REUSED\n"));
    CHECK(contains(output, "[09] decline: new customer + high amount + cross-border"));
    CHECK(contains(output, "-> 201 DECLINE score=75  hits=HIGH_AMOUNT+CROSS_BORDER+NEW_CUSTOMER_HIGH_AMOUNT "
                           "id=evl_000000000000000000000007\n"));
    CHECK(contains(output, "[10] prior-decline review: cross-border after decline"));
    CHECK(contains(output, "-> 201 REVIEW  score=35  hits=CROSS_BORDER+PRIOR_DECLINE_24H "
                           "id=evl_000000000000000000000008\n"));
    CHECK(contains(output, "\n[health] status=UP version=1.0.0 rulesVersion=1 "
                           "counts=ALLOW:4 REVIEW:3 DECLINE:1 total:8\n"));
    const std::string tail = "Demo completed successfully.\n";
    REQUIRE(output.size() >= tail.size());
    CHECK_EQ(output.compare(output.size() - tail.size(), tail.size(), tail), 0);
}

TEST_CASE("demo output is byte-for-byte repeatable across runs") {
    const std::string first = run_demo(RiskConfig{});
    const std::string second = run_demo(RiskConfig{});
    CHECK_EQ(first, second);
}

TEST_CASE("demo reflects custom rules configuration and rules version") {
    RiskConfig config;
    config.rulesVersion = "demo-v2";
    config.rules.highAmountThresholdMinor = 200'000;
    config.rules.highAmountPoints = 0;
    config.rules.newCustomerAmountThresholdMinor = 200'000;
    config.rules.crossBorderPoints = 0;
    config.rules.velocityPoints = 0;
    config.rules.priorDeclinePoints = 0;
    config.rules.velocityPriorCountThreshold = 1;
    const std::string output = run_demo(config);
    CHECK(contains(output, "rulesVersion=demo-v2"));
    // From the second velocity seed onward every payment sees a prior evaluation and hits VELOCITY_24H with 0 points.
    CHECK(contains(output, "[02] velocity seed 1"));
    CHECK(contains(output, "-> 201 ALLOW   score=0   hits=none id=evl_000000000000000000000002\n"));
    CHECK(contains(output, "[03] velocity seed 2"));
    CHECK(contains(output, "hits=VELOCITY_24H id=evl_000000000000000000000003\n"));
    CHECK(contains(output, "counts=ALLOW:8 REVIEW:0 DECLINE:0 total:8"));
}
