#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "risklens/config.hpp"
#include "risklens/domain.hpp"
#include "risklens/repository.hpp"
#include "risklens/rules.hpp"

namespace risklens {

/** Result of creating an evaluation, including whether an existing one was replayed. */
struct EvaluationResult {
    EvaluationRecord record;
    bool replayed = false;
};

/** Service health, rules metadata and persisted counts by decision. */
struct HealthStatus {
    std::string status = "UP";
    std::string version;
    std::string rulesVersion;
    std::int64_t allow = 0;
    std::int64_t review = 0;
    std::int64_t decline = 0;
    std::int64_t total = 0;
};

/** Returns epoch milliseconds (UTC) and is injectable for deterministic tests/demo. */
using ClockFn = std::function<std::int64_t()>;

/** Produces evaluation identifiers of the form evl_<24 hex>. */
using IdGeneratorFn = std::function<std::string()>;

/** Default generator: 96 pseudo-random bits rendered as 24 lowercase hex digits. */
class RandomIdGenerator {
public:
    RandomIdGenerator();
    std::string next();

private:
    std::mutex mutex_;
    std::mt19937_64 engine_;
};

/** Demo generator producing predictable ids so the demo output is deterministic. */
class SequentialIdGenerator {
public:
    std::string next();

private:
    std::atomic<unsigned long long> counter_{0};
};

/** Coordinates idempotency, rule evaluation, persistence and read queries. */
class EvaluationService {
public:
    EvaluationService(EvaluationStore& store, const RiskConfig& config, ClockFn clock,
                      IdGeneratorFn idGenerator);

    /**
     * Evaluates a payment and persists the decision. With an idempotency key, the same
     * key and payload replays the stored evaluation; the same key with a different payload
     * raises a 409 conflict.
     */
    EvaluationResult create(const EvaluationRequest& request,
                            const std::optional<std::string>& rawIdempotencyKey);

    EvaluationRecord getById(const std::string& id) const;

    std::vector<EvaluationRecord> list(const std::optional<std::string>& decisionParam,
                                       const std::optional<std::string>& customerIdParam, int limit) const;

private:
    static EvaluationResult replay(const EvaluationRecord& existing, const std::string& payloadHash);

    EvaluationStore& store_;
    RiskConfig config_;
    ClockFn clock_;
    IdGeneratorFn idGenerator_;
    RiskRuleEngine ruleEngine_;
};

/** Builds the /health payload from version metadata, rules version and stored rows. */
HealthStatus build_health(const EvaluationStore& store, const RiskConfig& config,
                          const std::string& version = kVersion);

/** Floor-truncates epoch milliseconds to whole seconds (matching Instant.truncatedTo(SECONDS)). */
std::int64_t truncate_to_seconds(std::int64_t epochMillis);

}  // namespace risklens
