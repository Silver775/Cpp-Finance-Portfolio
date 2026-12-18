#include <doctest.h>

#include <string>
#include <vector>

#include "risklens/repository.hpp"
#include "test_support.hpp"

using risklens::Decision;
using risklens::DuplicateKeyError;
using risklens::EvaluationRecord;
using risklens::EvaluationStore;
using risklens::RuleHit;

namespace {

EvaluationRecord record(const std::string& id, const std::string& customerId, std::int64_t createdAt,
                        Decision decision = Decision::ALLOW, std::optional<std::string> key = std::nullopt) {
    EvaluationRecord item;
    item.id = id;
    item.customerId = customerId;
    item.merchantId = "MER-1";
    item.amountMinor = 2500;
    item.currency = "EUR";
    item.cardCountry = "DE";
    item.ipCountry = "DE";
    item.idempotencyKey = std::move(key);
    item.payloadHash = "hash-" + id;
    item.score = decision == Decision::ALLOW ? 0 : (decision == Decision::REVIEW ? 30 : 75);
    item.decision = decision;
    item.rulesVersion = "1";
    item.createdAtMillis = createdAt;
    if (decision != Decision::ALLOW) {
        item.ruleHits.push_back(RuleHit{"HIGH_AMOUNT", 30, "Amount 100000 is at or above the high-amount threshold 100000."});
    }
    return item;
}

}  // namespace

TEST_CASE("in-memory store assigns increasing sequence numbers and finds by id") {
    EvaluationStore store;
    CHECK_FALSE(store.persistent());
    CHECK_FALSE(store.persistenceFile().has_value());

    const EvaluationRecord first = store.insert(record("evl_a", "CUST-1", 1000));
    const EvaluationRecord second = store.insert(record("evl_b", "CUST-2", 2000));
    CHECK_EQ(first.seq, 1);
    CHECK_EQ(second.seq, 2);

    const auto found = store.findById("evl_a");
    REQUIRE(found.has_value());
    CHECK_EQ(found->customerId, "CUST-1");
    CHECK_EQ(found->seq, 1);
    CHECK_FALSE(store.findById("missing").has_value());
}

TEST_CASE("store rejects duplicate ids and duplicate idempotency keys without advancing sequence") {
    EvaluationStore store;
    store.insert(record("evl_a", "CUST-1", 1000, Decision::ALLOW, std::string("key-1")));

    CHECK_THROWS_AS(store.insert(record("evl_a", "CUST-9", 2000)), DuplicateKeyError);
    CHECK_THROWS_AS(store.insert(record("evl_b", "CUST-9", 2000, Decision::ALLOW, std::string("key-1"))),
                    DuplicateKeyError);
    CHECK_EQ(store.countByDecision().at(Decision::ALLOW), 1);

    const EvaluationRecord next = store.insert(record("evl_c", "CUST-9", 3000));
    CHECK_EQ(next.seq, 2);

    const auto byKey = store.findByIdempotencyKey("key-1");
    REQUIRE(byKey.has_value());
    CHECK_EQ(byKey->id, "evl_a");
    CHECK_FALSE(store.findByIdempotencyKey("key-2").has_value());
}

TEST_CASE("store counts customer activity, declines and decisions") {
    EvaluationStore store;
    store.insert(record("evl_1", "CUST-A", 1000, Decision::ALLOW));
    store.insert(record("evl_2", "CUST-A", 2000, Decision::REVIEW));
    store.insert(record("evl_3", "CUST-A", 3000, Decision::DECLINE));
    store.insert(record("evl_4", "CUST-B", 3000, Decision::DECLINE));

    CHECK_EQ(store.countAllByCustomer("CUST-A"), 3);
    CHECK_EQ(store.countAllByCustomer("CUST-B"), 1);
    CHECK_EQ(store.countAllByCustomer("CUST-C"), 0);
    CHECK_EQ(store.countByCustomerSince("CUST-A", 2000), 2);
    CHECK_EQ(store.countByCustomerSince("CUST-A", 1999), 2);
    CHECK_EQ(store.countByCustomerSince("CUST-A", 1000), 3);
    CHECK_EQ(store.countByCustomerSince("CUST-A", 3001), 0);
    CHECK_EQ(store.countDeclinesByCustomerSince("CUST-A", 0), 1);
    CHECK_EQ(store.countDeclinesByCustomerSince("CUST-A", 3000), 1);
    CHECK_EQ(store.countDeclinesByCustomerSince("CUST-A", 3001), 0);
    CHECK_EQ(store.countDeclinesByCustomerSince("CUST-B", 3000), 1);

    const auto counts = store.countByDecision();
    CHECK_EQ(counts.at(Decision::ALLOW), 1);
    CHECK_EQ(counts.at(Decision::REVIEW), 1);
    CHECK_EQ(counts.at(Decision::DECLINE), 2);
}

TEST_CASE("store lists newest first, breaks ties by sequence and applies filters and limit") {
    EvaluationStore store;
    store.insert(record("evl_1", "CUST-A", 1000, Decision::ALLOW));
    store.insert(record("evl_2", "CUST-B", 3000, Decision::REVIEW));
    store.insert(record("evl_3", "CUST-A", 3000, Decision::DECLINE));
    store.insert(record("evl_4", "CUST-A", 2000, Decision::ALLOW));

    auto ids = [](const std::vector<EvaluationRecord>& items) {
        std::vector<std::string> result;
        for (const auto& item : items) {
            result.push_back(item.id);
        }
        return result;
    };

    CHECK_EQ(ids(store.findRecent(std::nullopt, std::nullopt, 50)),
             (std::vector<std::string>{"evl_3", "evl_2", "evl_4", "evl_1"}));
    CHECK_EQ(ids(store.findRecent(std::nullopt, std::nullopt, 2)),
             (std::vector<std::string>{"evl_3", "evl_2"}));
    CHECK_EQ(ids(store.findRecent(Decision::ALLOW, std::nullopt, 50)),
             (std::vector<std::string>{"evl_4", "evl_1"}));
    CHECK_EQ(ids(store.findRecent(std::nullopt, std::string("CUST-A"), 50)),
             (std::vector<std::string>{"evl_3", "evl_4", "evl_1"}));
    CHECK_EQ(ids(store.findRecent(Decision::REVIEW, std::string("CUST-B"), 50)),
             (std::vector<std::string>{"evl_2"}));
    CHECK(store.findRecent(Decision::DECLINE, std::string("CUST-B"), 50).empty());
    CHECK(store.findRecent(std::nullopt, std::nullopt, 0).empty());
    CHECK(store.findRecent(std::nullopt, std::nullopt, -1).empty());
}

TEST_CASE("file-backed store persists a JSON snapshot and reloads it") {
    testsupport::TempDir dir;
    const auto file = dir.file("nested/store.json");

    {
        EvaluationStore store(file);
        CHECK(store.persistent());
        CHECK(store.persistenceFile().has_value());
        CHECK_EQ(store.persistenceFile()->string(), file.string());
        store.insert(record("evl_1", "CUST-A", 1000, Decision::ALLOW, std::string("key-1")));
        store.insert(record("evl_2", "CUST-A", 2000, Decision::REVIEW));
        store.insert(record("evl_3", "CUST-B", 3000, Decision::DECLINE));
        store.insert(record("evl_4", "CUST-B", 4000, Decision::REVIEW));
        CHECK(std::filesystem::exists(file));
        CHECK_FALSE(std::filesystem::exists(file.string() + ".tmp"));
    }

    const std::string raw = testsupport::TempDir::read_file(file);
    CHECK(raw.find("\"formatVersion\": 1") != std::string::npos);
    CHECK(raw.find("\"nextSeq\": 5") != std::string::npos);
    CHECK(raw.find("\"idempotencyKey\": \"key-1\"") != std::string::npos);
    CHECK(raw.find("\"idempotencyKey\": null") != std::string::npos);
    CHECK(raw.find("\"ruleHits\"") != std::string::npos);

    EvaluationStore reloaded(file);
    const auto first = reloaded.findById("evl_1");
    REQUIRE(first.has_value());
    CHECK_EQ(first->customerId, "CUST-A");
    CHECK_EQ(first->amountMinor, 2500);
    CHECK_EQ(first->decision, Decision::ALLOW);
    CHECK(first->idempotencyKey.has_value());
    CHECK_EQ(*first->idempotencyKey, "key-1");
    CHECK_EQ(first->ruleHits.size(), 0U);
    CHECK_EQ(first->seq, 1);

    const auto third = reloaded.findById("evl_3");
    REQUIRE(third.has_value());
    CHECK(third->decision == Decision::DECLINE);
    REQUIRE_EQ(third->ruleHits.size(), 1U);
    CHECK_EQ(third->ruleHits[0].code, "HIGH_AMOUNT");
    CHECK_EQ(third->ruleHits[0].points, 30);

    CHECK(reloaded.findByIdempotencyKey("key-1").has_value());

    // Overwriting an existing snapshot (the Windows-safe replace branch) keeps the newest state.
    const EvaluationRecord fifth = reloaded.insert(record("evl_5", "CUST-C", 5000));
    CHECK_EQ(fifth.seq, 5);
    EvaluationStore secondReload(file);
    CHECK_EQ(secondReload.countByDecision().at(Decision::ALLOW), 2);
    CHECK_EQ(secondReload.countByDecision().at(Decision::REVIEW), 2);
    CHECK_EQ(secondReload.countByDecision().at(Decision::DECLINE), 1);
}

TEST_CASE("file-backed store refuses corrupt snapshots with a clear error") {
    testsupport::TempDir dir;
    const auto corrupt = dir.file("corrupt.json");
    testsupport::TempDir::write_file(corrupt, "{not json");
    CHECK_THROWS_WITH_AS(EvaluationStore{corrupt}, doctest::Contains("cannot load store:"), std::runtime_error);

    const auto missingFields = dir.file("missing.json");
    testsupport::TempDir::write_file(missingFields, "{\"formatVersion\":1}");
    CHECK_THROWS_WITH_AS(EvaluationStore{missingFields}, doctest::Contains("cannot load store:"), std::runtime_error);

    const auto badDecision = dir.file("bad-decision.json");
    testsupport::TempDir::write_file(badDecision,
            "{\"formatVersion\":1,\"nextSeq\":2,\"evaluations\":[{\"seq\":1,\"id\":\"evl_x\",\"customerId\":\"C\","
            "\"merchantId\":\"M\",\"amountMinor\":1,\"currency\":\"EUR\",\"cardCountry\":\"DE\",\"ipCountry\":\"DE\","
            "\"idempotencyKey\":null,\"payloadHash\":\"h\",\"score\":0,\"decision\":\"MAYBE\",\"rulesVersion\":\"1\","
            "\"createdAtMillis\":0,\"ruleHits\":[]}]}");
    CHECK_THROWS_WITH_AS(EvaluationStore{badDecision}, doctest::Contains("unknown decision 'MAYBE'"),
                         std::runtime_error);
}

TEST_CASE("file-backed store recovers a lower stored nextSeq from the maximum sequence") {
    testsupport::TempDir dir;
    const auto file = dir.file("recover.json");
    {
        EvaluationStore store(file);
        store.insert(record("evl_1", "CUST-A", 1000));
        store.insert(record("evl_2", "CUST-A", 2000));
    }
    std::string content = testsupport::TempDir::read_file(file);
    const std::string needle = "\"nextSeq\": 3";
    const auto position = content.find(needle);
    REQUIRE(position != std::string::npos);
    content.replace(position, needle.size(), "\"nextSeq\": 1");
    testsupport::TempDir::write_file(file, content);

    EvaluationStore reloaded(file);
    const EvaluationRecord next = reloaded.insert(record("evl_3", "CUST-A", 3000));
    CHECK_EQ(next.seq, 3);
}

TEST_CASE("file-backed store rolls back the insert when the snapshot cannot be written") {
    testsupport::TempDir dir;
    // A regular file where the parent directory should be makes snapshot creation fail on every platform.
    const auto blocker = dir.file("blocked");
    testsupport::TempDir::write_file(blocker, "not a directory");
    const auto target = blocker / "store.json";
    EvaluationStore store(target);
    CHECK_THROWS_WITH_AS(store.insert(record("evl_1", "CUST-A", 1000)), doctest::Contains("cannot write store:"),
                         std::runtime_error);
    CHECK_FALSE(store.findById("evl_1").has_value());
    CHECK_EQ(store.countByDecision().at(Decision::ALLOW), 0);

    // Once the blocking file is removed, the same store instance can persist normally.
    std::filesystem::remove(blocker);
    const EvaluationRecord ok = store.insert(record("evl_2", "CUST-A", 2000));
    CHECK_EQ(ok.seq, 1);
    CHECK(std::filesystem::exists(target));
}
