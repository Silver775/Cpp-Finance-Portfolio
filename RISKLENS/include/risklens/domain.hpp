#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace risklens {

/** Shared validation patterns and their human-readable descriptions. */
inline constexpr const char* kIdentifierRegex = "^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$";
inline constexpr const char* kCurrencyRegex = "^[A-Z]{3}$";
inline constexpr const char* kCountryRegex = "^[A-Z]{2}$";
inline constexpr const char* kIdentifierMessage =
        "must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters)";
inline constexpr const char* kCurrencyMessage = "must match ^[A-Z]{3}$ (three uppercase letters)";
inline constexpr const char* kCountryMessage = "must match ^[A-Z]{2}$ (two uppercase letters)";

/** Final decision produced by the risk rule engine. */
enum class Decision { ALLOW, REVIEW, DECLINE };

std::string to_string(Decision decision);
std::optional<Decision> parse_decision(const std::string& value);

/** Validated payment evaluation request accepted by POST /evaluations. */
struct EvaluationRequest {
    std::string customerId;
    std::string merchantId;
    std::int64_t amountMinor = 0;
    std::string currency;
    std::string cardCountry;
    std::string ipCountry;
};

/** Prior activity of a customer before the evaluation being created. */
struct CustomerHistory {
    std::int64_t totalPriorEvaluations = 0;
    std::int64_t velocityWindowEvaluations = 0;
    std::int64_t priorDeclineWindowDeclines = 0;
};

/** One rule contribution to a risk evaluation. */
struct RuleHit {
    std::string code;
    int points = 0;
    std::string description;
};

/** Result of applying every rule: raw score, capped score, decision and ordered hits. */
struct RuleEvaluation {
    int rawScore = 0;
    int score = 0;
    Decision decision = Decision::ALLOW;
    std::vector<RuleHit> hits;
};

/** Stored evaluation with its ordered rule hits. Timestamps are epoch milliseconds. */
struct EvaluationRecord {
    std::int64_t seq = 0;
    std::string id;
    std::string customerId;
    std::string merchantId;
    std::int64_t amountMinor = 0;
    std::string currency;
    std::string cardCountry;
    std::string ipCountry;
    std::optional<std::string> idempotencyKey;
    std::string payloadHash;
    int score = 0;
    Decision decision = Decision::ALLOW;
    std::string rulesVersion;
    std::int64_t createdAtMillis = 0;
    std::vector<RuleHit> ruleHits;
};

}  // namespace risklens
