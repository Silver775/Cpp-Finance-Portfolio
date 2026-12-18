#include <doctest.h>

#include <atomic>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "risklens/crypto.hpp"
#include "risklens/errors.hpp"
#include "risklens/repository.hpp"
#include "risklens/service.hpp"
#include "test_support.hpp"

using risklens::ApiException;
using risklens::Decision;
using risklens::EvaluationRecord;
using risklens::EvaluationRequest;
using risklens::EvaluationResult;
using risklens::EvaluationService;
using risklens::EvaluationStore;
using risklens::HealthStatus;
using risklens::RiskConfig;
using risklens::SequentialIdGenerator;
using risklens::build_health;
using risklens::truncate_to_seconds;

namespace {

EvaluationRequest payment(const std::string& customerId, std::int64_t amountMinor, const std::string& cardCountry,
                          const std::string& ipCountry, const std::string& currency = "EUR") {
    return EvaluationRequest{customerId, "MER-1", amountMinor, currency, cardCountry, ipCountry};
}

struct Fixture {
    EvaluationStore store;
    RiskConfig config;
    SequentialIdGenerator ids;
    std::int64_t now = testsupport::base_millis();
    EvaluationService service{store, config, [this] { return now; }, [this] { return ids.next(); }};
};

}  // namespace

TEST_CASE("service creates an ALLOW evaluation with a sequential id and truncated timestamp") {
    EvaluationStore store;
    const RiskConfig config;
    SequentialIdGenerator ids;
    std::int64_t now = testsupport::base_millis() + 987;  // sub-second part is truncated
    EvaluationService service(store, config, [&now] { return now; }, [&ids] { return ids.next(); });

    const EvaluationResult result = service.create(payment("CUST-1", 2500, "DE", "DE"), std::nullopt);
    CHECK_FALSE(result.replayed);
    CHECK_EQ(result.record.id, "evl_000000000000000000000001");
    CHECK_EQ(result.record.seq, 1);
    CHECK_EQ(result.record.customerId, "CUST-1");
    CHECK_EQ(result.record.merchantId, "MER-1");
    CHECK_EQ(result.record.amountMinor, 2500);
    CHECK_EQ(result.record.currency, "EUR");
    CHECK_EQ(result.record.cardCountry, "DE");
    CHECK_EQ(result.record.ipCountry, "DE");
    CHECK_FALSE(result.record.idempotencyKey.has_value());
    CHECK_EQ(result.record.payloadHash.size(), 64U);
    CHECK_EQ(result.record.payloadHash,
             risklens::payload_hash(payment("CUST-1", 2500, "DE", "DE")));
    CHECK_EQ(result.record.score, 0);
    CHECK(result.record.decision == Decision::ALLOW);
    CHECK_EQ(result.record.rulesVersion, "1");
    CHECK_EQ(result.record.createdAtMillis, testsupport::base_millis());
    CHECK(result.record.ruleHits.empty());
    CHECK_EQ(service.getById(result.record.id).id, result.record.id);
}

TEST_CASE("service throws 404 EVALUATION_NOT_FOUND for unknown ids") {
    Fixture f;
    try {
        (void)f.service.getById("evl_missing");
        FAIL("expected ApiException");
    } catch (const ApiException& ex) {
        CHECK_EQ(ex.status(), 404);
        CHECK_EQ(ex.code(), "EVALUATION_NOT_FOUND");
        CHECK_EQ(std::string(ex.what()), "Evaluation 'evl_missing' was not found.");
    }
}

TEST_CASE("service builds REVIEW with ordered hits and applies the new-customer rule only once") {
    Fixture f;
    const EvaluationResult first = f.service.create(payment("CUST-CROSS", 60'000, "DE", "FR"), std::nullopt);
    CHECK_EQ(first.record.score, 45);
    CHECK(first.record.decision == Decision::REVIEW);
    REQUIRE_EQ(first.record.ruleHits.size(), 2U);
    CHECK_EQ(first.record.ruleHits[0].code, "CROSS_BORDER");
    CHECK_EQ(first.record.ruleHits[0].points, 20);
    CHECK_EQ(first.record.ruleHits[0].description, "Card country DE differs from IP country FR.");
    CHECK_EQ(first.record.ruleHits[1].code, "NEW_CUSTOMER_HIGH_AMOUNT");
    CHECK_EQ(first.record.ruleHits[1].points, 25);
    CHECK_EQ(first.record.ruleHits[1].description,
             "No prior evaluations for customer and amount 60000 is at or above 50000.");

    const EvaluationResult second = f.service.create(payment("CUST-CROSS", 60'000, "DE", "FR"), std::nullopt);
    CHECK(second.record.id != first.record.id);
    CHECK_EQ(second.record.score, 20);
    CHECK(second.record.decision == Decision::ALLOW);
    REQUIRE_EQ(second.record.ruleHits.size(), 1U);
    CHECK_EQ(second.record.ruleHits[0].code, "CROSS_BORDER");
}

TEST_CASE("service creates DECLINE and a follow-up prior-decline REVIEW") {
    Fixture f;
    const EvaluationResult decline = f.service.create(payment("CUST-D", 150'000, "US", "NG", "USD"), std::nullopt);
    CHECK_EQ(decline.record.score, 75);
    CHECK(decline.record.decision == Decision::DECLINE);
    REQUIRE_EQ(decline.record.ruleHits.size(), 3U);
    CHECK_EQ(decline.record.ruleHits[0].code, "HIGH_AMOUNT");
    CHECK_EQ(decline.record.ruleHits[1].code, "CROSS_BORDER");
    CHECK_EQ(decline.record.ruleHits[2].code, "NEW_CUSTOMER_HIGH_AMOUNT");

    const EvaluationResult priorDecline = f.service.create(payment("CUST-D", 1000, "DE", "FR"), std::nullopt);
    CHECK_EQ(priorDecline.record.score, 35);
    CHECK(priorDecline.record.decision == Decision::REVIEW);
    REQUIRE_EQ(priorDecline.record.ruleHits.size(), 2U);
    CHECK_EQ(priorDecline.record.ruleHits[0].code, "CROSS_BORDER");
    CHECK_EQ(priorDecline.record.ruleHits[1].code, "PRIOR_DECLINE_24H");
    CHECK_EQ(priorDecline.record.ruleHits[1].description,
             "Customer has 1 prior DECLINE evaluations within PT24H (threshold 1).");
}

TEST_CASE("service triggers VELOCITY_24H on the fourth evaluation for the same customer") {
    Fixture f;
    for (int index = 0; index < 3; ++index) {
        const EvaluationResult seed = f.service.create(payment("CUST-V", 1000, "DE", "DE"), std::nullopt);
        CHECK(seed.record.decision == Decision::ALLOW);
        CHECK(seed.record.ruleHits.empty());
    }
    const EvaluationResult fourth = f.service.create(payment("CUST-V", 100'000, "DE", "DE"), std::nullopt);
    CHECK_EQ(fourth.record.score, 50);
    CHECK(fourth.record.decision == Decision::REVIEW);
    REQUIRE_EQ(fourth.record.ruleHits.size(), 2U);
    CHECK_EQ(fourth.record.ruleHits[0].code, "HIGH_AMOUNT");
    CHECK_EQ(fourth.record.ruleHits[1].code, "VELOCITY_24H");
    CHECK_EQ(fourth.record.ruleHits[1].description, "Customer has 3 prior evaluations within PT24H (threshold 3).");
}

TEST_CASE("service replays identical key and payload and rejects a different payload with 409") {
    Fixture f;
    const EvaluationRequest request = payment("CUST-I", 60'000, "DE", "FR");
    const EvaluationResult first = f.service.create(request, std::string("idem-key-1"));
    CHECK_FALSE(first.replayed);
    REQUIRE(first.record.idempotencyKey.has_value());
    CHECK_EQ(*first.record.idempotencyKey, "idem-key-1");

    const EvaluationResult replay = f.service.create(request, std::string("idem-key-1"));
    CHECK(replay.replayed);
    CHECK_EQ(replay.record.id, first.record.id);
    CHECK_EQ(replay.record.score, 45);
    CHECK(replay.record.decision == Decision::REVIEW);
    CHECK_EQ(replay.record.ruleHits.size(), 2U);
    CHECK_EQ(f.store.countByDecision().at(Decision::REVIEW), 1);

    try {
        (void)f.service.create(payment("CUST-I", 65'000, "DE", "FR"), std::string("idem-key-1"));
        FAIL("expected conflict");
    } catch (const ApiException& ex) {
        CHECK_EQ(ex.status(), 409);
        CHECK_EQ(ex.code(), "IDEMPOTENCY_KEY_REUSED");
        CHECK_EQ(std::string(ex.what()), "Idempotency-Key was already used with a different payload.");
    }
    CHECK_EQ(f.store.countByDecision().at(Decision::REVIEW), 1);
    CHECK(f.service.create(request, std::string("idem-key-1")).replayed);
}

TEST_CASE("service validates the idempotency key before touching the store") {
    Fixture f;
    try {
        (void)f.service.create(payment("CUST-I", 2500, "DE", "DE"), std::string("-bad"));
        FAIL("expected invalid key");
    } catch (const ApiException& ex) {
        CHECK_EQ(ex.status(), 422);
        CHECK_EQ(ex.code(), "INVALID_IDEMPOTENCY_KEY");
    }
    CHECK_EQ(build_health(f.store, f.config).total, 0);
}

TEST_CASE("service creates distinct evaluations for different keys or no key") {
    Fixture f;
    const EvaluationRequest request = payment("CUST-I3", 2500, "DE", "DE");
    const auto first = f.service.create(request, std::string("idem-key-3"));
    const auto second = f.service.create(request, std::string("idem-key-4"));
    const auto third = f.service.create(request, std::nullopt);
    CHECK_FALSE(first.replayed);
    CHECK_FALSE(second.replayed);
    CHECK_FALSE(third.replayed);
    const std::set<std::string> ids{first.record.id, second.record.id, third.record.id};
    CHECK_EQ(ids.size(), 3U);
    CHECK_EQ(build_health(f.store, f.config).total, 3);
}

TEST_CASE("service resolves concurrent creations with the same idempotency key into one row") {
    EvaluationStore store;
    const RiskConfig config;
    SequentialIdGenerator ids;
    EvaluationService service(store, config, testsupport::base_millis, [&ids] { return ids.next(); });

    const EvaluationRequest request = payment("CUST-RACE", 60'000, "DE", "FR");
    constexpr int kThreads = 8;
    std::vector<EvaluationResult> results(kThreads);
    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] { results[static_cast<std::size_t>(i)] = service.create(request, std::string("race-key")); });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    std::set<std::string> distinctIds;
    int replays = 0;
    for (const EvaluationResult& result : results) {
        distinctIds.insert(result.record.id);
        if (result.replayed) {
            ++replays;
        }
    }
    CHECK_EQ(distinctIds.size(), 1U);
    CHECK_EQ(replays, kThreads - 1);
    CHECK_EQ(store.countByDecision().at(Decision::REVIEW), 1);
}

TEST_CASE("service keeps an exact 24h window boundary and expires it one second later") {
    Fixture f;
    for (int index = 0; index < 3; ++index) {
        f.service.create(payment("CUST-W", 1000, "DE", "DE"), std::nullopt);
    }
    f.now += 24 * 3600 * 1000;
    const EvaluationResult boundaryVelocity = f.service.create(payment("CUST-W", 1000, "DE", "DE"), std::nullopt);
    CHECK_EQ(boundaryVelocity.record.createdAtMillis, testsupport::base_millis() + 24 * 3600 * 1000);
    CHECK_EQ(boundaryVelocity.record.score, 20);
    CHECK(boundaryVelocity.record.decision == Decision::ALLOW);
    REQUIRE_EQ(boundaryVelocity.record.ruleHits.size(), 1U);
    CHECK_EQ(boundaryVelocity.record.ruleHits[0].code, "VELOCITY_24H");

    f.now += 1000;
    const EvaluationResult expiredVelocity = f.service.create(payment("CUST-W", 1000, "DE", "DE"), std::nullopt);
    CHECK_EQ(expiredVelocity.record.score, 0);
    CHECK(expiredVelocity.record.decision == Decision::ALLOW);
    CHECK(expiredVelocity.record.ruleHits.empty());

    const EvaluationResult decline = f.service.create(payment("CUST-PD", 150'000, "US", "NG", "USD"), std::nullopt);
    CHECK(decline.record.decision == Decision::DECLINE);
    f.now += 24 * 3600 * 1000;
    const EvaluationResult boundaryDecline = f.service.create(payment("CUST-PD", 1000, "DE", "FR"), std::nullopt);
    CHECK_EQ(boundaryDecline.record.score, 35);
    CHECK(boundaryDecline.record.decision == Decision::REVIEW);
    REQUIRE_EQ(boundaryDecline.record.ruleHits.size(), 2U);
    CHECK_EQ(boundaryDecline.record.ruleHits[0].code, "CROSS_BORDER");
    CHECK_EQ(boundaryDecline.record.ruleHits[1].code, "PRIOR_DECLINE_24H");

    f.now += 1000;
    const EvaluationResult expiredDecline = f.service.create(payment("CUST-PD", 1000, "DE", "FR"), std::nullopt);
    CHECK_EQ(expiredDecline.record.score, 20);
    CHECK(expiredDecline.record.decision == Decision::ALLOW);
    REQUIRE_EQ(expiredDecline.record.ruleHits.size(), 1U);
    CHECK_EQ(expiredDecline.record.ruleHits[0].code, "CROSS_BORDER");
}

TEST_CASE("service treats a customer as returning even after activity windows expire") {
    Fixture f;
    f.service.create(payment("CUST-OLD", 1000, "DE", "DE"), std::nullopt);
    f.now += 72 * 3600 * 1000;
    const EvaluationResult returning = f.service.create(payment("CUST-OLD", 60'000, "DE", "FR"), std::nullopt);
    CHECK_EQ(returning.record.score, 20);
    CHECK(returning.record.decision == Decision::ALLOW);
    REQUIRE_EQ(returning.record.ruleHits.size(), 1U);
    CHECK_EQ(returning.record.ruleHits[0].code, "CROSS_BORDER");
}

TEST_CASE("service handles huge windows without overflowing signed arithmetic") {
    EvaluationStore store;
    RiskConfig config;
    config.rules.velocityWindowSeconds = std::numeric_limits<std::int64_t>::max();
    config.rules.priorDeclineWindowSeconds = std::numeric_limits<std::int64_t>::max();
    SequentialIdGenerator ids;
    std::int64_t now = std::numeric_limits<std::int64_t>::min() + 50'000;
    EvaluationService service(store, config, [&now] { return now; }, [&ids] { return ids.next(); });
    const EvaluationResult result = service.create(payment("CUST-MIN", 1000, "DE", "DE"), std::nullopt);
    CHECK_EQ(result.record.score, 0);
    CHECK_EQ(result.record.createdAtMillis, truncate_to_seconds(now));
}

TEST_CASE("service records the configured rules version and rejected store errors are rethrown without a key") {
    EvaluationStore store;
    RiskConfig config;
    config.rulesVersion = "v9";
    int calls = 0;
    auto ids = [&calls] {
        ++calls;
        return "evl_" + std::string(24, 'a');
    };
    EvaluationService service(store, config, testsupport::base_millis, ids);
    const EvaluationResult first = service.create(payment("CUST-1", 1000, "DE", "DE"), std::nullopt);
    CHECK_EQ(first.record.rulesVersion, "v9");
    CHECK_THROWS_AS(service.create(payment("CUST-2", 1000, "DE", "DE"), std::nullopt), risklens::DuplicateKeyError);
    CHECK_EQ(calls, 2);
    CHECK_EQ(store.countByDecision().at(Decision::ALLOW), 1);
}

TEST_CASE("service lists evaluations with filters and validates query parameters") {
    Fixture f;
    auto createAt = [&f](std::int64_t when, const std::string& customer, std::int64_t amount, const std::string& card,
                         const std::string& ip) {
        f.now = when;
        return f.service.create(payment(customer, amount, card, ip), std::nullopt).record.id;
    };
    const std::int64_t base = testsupport::base_millis();
    const std::string id1 = createAt(base, "CUST-A", 1000, "DE", "DE");
    const std::string id2 = createAt(base + 60'000, "CUST-B", 60'000, "DE", "FR");
    const std::string id3 = createAt(base + 120'000, "CUST-A", 150'000, "DE", "FR");
    const std::string id4 = createAt(base + 180'000, "CUST-C", 150'000, "US", "NG");
    const std::string id5 = createAt(base + 240'000, "CUST-A", 1000, "DE", "DE");
    const std::string id6 = createAt(base + 300'000, "CUST-A", 1000, "DE", "DE");

    auto ids = [&f](const std::optional<std::string>& decision, const std::optional<std::string>& customer, int limit) {
        std::vector<std::string> result;
        for (const EvaluationRecord& record : f.service.list(decision, customer, limit)) {
            result.push_back(record.id);
        }
        return result;
    };

    CHECK_EQ(ids(std::nullopt, std::nullopt, 50), (std::vector<std::string>{id6, id5, id4, id3, id2, id1}));
    CHECK_EQ(ids(std::nullopt, std::string("CUST-A"), 50), (std::vector<std::string>{id6, id5, id3, id1}));
    CHECK_EQ(ids(std::string("REVIEW"), std::nullopt, 50), (std::vector<std::string>{id3, id2}));
    CHECK_EQ(ids(std::string("DECLINE"), std::nullopt, 50), (std::vector<std::string>{id4}));
    CHECK_EQ(ids(std::string("REVIEW"), std::string("CUST-B"), 50), (std::vector<std::string>{id2}));
    CHECK_EQ(ids(std::string("ALLOW"), std::string("CUST-C"), 50), std::vector<std::string>{});
    CHECK_EQ(ids(std::nullopt, std::nullopt, 2), (std::vector<std::string>{id6, id5}));
    CHECK_EQ(ids(std::nullopt, std::string("CUST-A"), 1), (std::vector<std::string>{id6}));
    CHECK_EQ(ids(std::nullopt, std::nullopt, 200).size(), 6U);

    auto expectInvalid = [&f](const std::optional<std::string>& decision, const std::optional<std::string>& customer,
                              int limit, const std::string& message) {
        try {
            (void)f.service.list(decision, customer, limit);
            FAIL("expected INVALID_QUERY_PARAMETER");
        } catch (const ApiException& ex) {
            CHECK_EQ(ex.status(), 400);
            CHECK_EQ(ex.code(), "INVALID_QUERY_PARAMETER");
            CHECK_EQ(std::string(ex.what()), message);
        }
    };
    expectInvalid(std::string("MAYBE"), std::nullopt, 50, "decision must be one of ALLOW, REVIEW, DECLINE.");
    expectInvalid(std::string("allow"), std::nullopt, 50, "decision must be one of ALLOW, REVIEW, DECLINE.");
    expectInvalid(std::string(""), std::nullopt, 50, "decision must be one of ALLOW, REVIEW, DECLINE.");
    expectInvalid(std::nullopt, std::nullopt, 0, "limit must be between 1 and 200.");
    expectInvalid(std::nullopt, std::nullopt, 201, "limit must be between 1 and 200.");
    expectInvalid(std::nullopt, std::nullopt, -1, "limit must be between 1 and 200.");
    expectInvalid(std::nullopt, std::string("-bad"), 50,
                  "customerId must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters).");
    expectInvalid(std::nullopt, std::string(41, 'a'), 50,
                  "customerId must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters).");
}

TEST_CASE("health reports version, rules version and decision counts") {
    Fixture f;
    HealthStatus health = build_health(f.store, f.config);
    CHECK_EQ(health.status, "UP");
    CHECK_EQ(health.version, "1.0.0");
    CHECK_EQ(health.rulesVersion, "1");
    CHECK_EQ(health.allow, 0);
    CHECK_EQ(health.review, 0);
    CHECK_EQ(health.decline, 0);
    CHECK_EQ(health.total, 0);

    f.service.create(payment("CUST-H1", 2500, "DE", "DE"), std::nullopt);
    f.service.create(payment("CUST-H2", 60'000, "DE", "FR"), std::nullopt);
    f.service.create(payment("CUST-H3", 150'000, "US", "NG", "USD"), std::nullopt);
    f.service.create(payment("CUST-H4", 150'000, "US", "NG", "USD"), std::nullopt);
    health = build_health(f.store, f.config);
    CHECK_EQ(health.allow, 1);
    CHECK_EQ(health.review, 1);
    CHECK_EQ(health.decline, 2);
    CHECK_EQ(health.total, 4);
    CHECK_EQ(build_health(f.store, f.config, "2.0.0").version, "2.0.0");
    CHECK_EQ(build_health(f.store, f.config, "").version, "unknown");
}

TEST_CASE("id generators and timestamp truncation behave as documented") {
    SequentialIdGenerator sequential;
    CHECK_EQ(sequential.next(), "evl_000000000000000000000001");
    CHECK_EQ(sequential.next(), "evl_000000000000000000000002");

    risklens::RandomIdGenerator random;
    std::set<std::string> seen;
    for (int i = 0; i < 100; ++i) {
        const std::string id = random.next();
        REQUIRE_EQ(id.size(), 28U);
        CHECK_EQ(id.substr(0, 4), "evl_");
        for (std::size_t j = 4; j < id.size(); ++j) {
            const char ch = id[j];
            CHECK(((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f')));
        }
        seen.insert(id);
    }
    CHECK_EQ(seen.size(), 100U);

    CHECK_EQ(truncate_to_seconds(0), 0);
    CHECK_EQ(truncate_to_seconds(1999), 1000);
    CHECK_EQ(truncate_to_seconds(1000), 1000);
    CHECK_EQ(truncate_to_seconds(-1), -1000);
    CHECK_EQ(truncate_to_seconds(-1000), -1000);
    CHECK_EQ(truncate_to_seconds(-1001), -2000);
}
