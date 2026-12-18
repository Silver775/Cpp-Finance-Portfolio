#include "risklens/service.hpp"

#include <iomanip>
#include <limits>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include "risklens/crypto.hpp"
#include "risklens/errors.hpp"

namespace risklens {

namespace {

constexpr int kMinListLimit = 1;
constexpr int kMaxListLimit = 200;

std::int64_t window_millis(std::int64_t seconds) {
    if (seconds > std::numeric_limits<std::int64_t>::max() / 1000) {
        return std::numeric_limits<std::int64_t>::max();
    }
    return seconds * 1000;
}

std::int64_t saturating_subtract(std::int64_t value, std::int64_t amount) {
    if (amount > 0 && value < std::numeric_limits<std::int64_t>::min() + amount) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return value - amount;
}

}  // namespace

RandomIdGenerator::RandomIdGenerator() {
    std::random_device device;
    std::seed_seq seed{device(), device(), device(), device(), device(), device()};
    engine_.seed(seed);
}

std::string RandomIdGenerator::next() {
    static constexpr char kHex[] = "0123456789abcdef";
    std::uint64_t first = 0;
    std::uint64_t second = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        first = engine_();
        second = engine_();
    }
    std::string result = "evl_";
    result.reserve(28);
    for (int i = 7; i >= 0; --i) {
        const auto byte = static_cast<unsigned int>((first >> (i * 8)) & 0xffU);
        result += kHex[(byte >> 4U) & 0x0fU];
        result += kHex[byte & 0x0fU];
    }
    for (int i = 3; i >= 0; --i) {
        const auto byte = static_cast<unsigned int>((second >> (i * 8)) & 0xffU);
        result += kHex[(byte >> 4U) & 0x0fU];
        result += kHex[byte & 0x0fU];
    }
    return result;
}

std::string SequentialIdGenerator::next() {
    const unsigned long long value = ++counter_;
    std::ostringstream out;
    out << "evl_" << std::hex << std::nouppercase << std::setw(24) << std::setfill('0') << value;
    return out.str();
}

std::int64_t truncate_to_seconds(std::int64_t epochMillis) {
    std::int64_t seconds = epochMillis / 1000;
    if (epochMillis % 1000 != 0 && epochMillis < 0) {
        --seconds;
    }
    return seconds * 1000;
}

EvaluationService::EvaluationService(EvaluationStore& store, const RiskConfig& config, ClockFn clock,
                                     IdGeneratorFn idGenerator)
    : store_(store),
      config_(config),
      clock_(std::move(clock)),
      idGenerator_(std::move(idGenerator)),
      ruleEngine_(config.rules) {}

EvaluationResult EvaluationService::replay(const EvaluationRecord& existing, const std::string& payloadHash) {
    if (existing.payloadHash != payloadHash) {
        throw ApiException::idempotencyConflict();
    }
    return EvaluationResult{existing, true};
}

EvaluationResult EvaluationService::create(const EvaluationRequest& request,
                                           const std::optional<std::string>& rawIdempotencyKey) {
    const std::optional<std::string> idempotencyKey = validate_idempotency_key(rawIdempotencyKey);
    const std::string hash = payload_hash(request);
    if (idempotencyKey.has_value()) {
        const std::optional<EvaluationRecord> existing = store_.findByIdempotencyKey(*idempotencyKey);
        if (existing.has_value()) {
            return replay(*existing, hash);
        }
    }

    const std::int64_t createdAt = truncate_to_seconds(clock_());
    const RuleSettings& rules = config_.rules;
    const CustomerHistory history{
            store_.countAllByCustomer(request.customerId),
            store_.countByCustomerSince(request.customerId,
                                        saturating_subtract(createdAt, window_millis(rules.velocityWindowSeconds))),
            store_.countDeclinesByCustomerSince(
                    request.customerId,
                    saturating_subtract(createdAt, window_millis(rules.priorDeclineWindowSeconds)))};
    const RuleEvaluation evaluation = ruleEngine_.evaluate(request, history);

    EvaluationRecord record;
    record.seq = 0;
    record.id = idGenerator_();
    record.customerId = request.customerId;
    record.merchantId = request.merchantId;
    record.amountMinor = request.amountMinor;
    record.currency = request.currency;
    record.cardCountry = request.cardCountry;
    record.ipCountry = request.ipCountry;
    record.idempotencyKey = idempotencyKey;
    record.payloadHash = hash;
    record.score = evaluation.score;
    record.decision = evaluation.decision;
    record.rulesVersion = config_.rulesVersion;
    record.createdAtMillis = createdAt;
    record.ruleHits = evaluation.hits;

    try {
        const EvaluationRecord inserted = store_.insert(record);
        return EvaluationResult{inserted, false};
    } catch (const DuplicateKeyError&) {
        if (!idempotencyKey.has_value()) {
            throw;
        }
        const std::optional<EvaluationRecord> concurrent = store_.findByIdempotencyKey(*idempotencyKey);
        if (!concurrent.has_value()) {
            throw;
        }
        return replay(*concurrent, hash);
    }
}

EvaluationRecord EvaluationService::getById(const std::string& id) const {
    const std::optional<EvaluationRecord> record = store_.findById(id);
    if (!record.has_value()) {
        throw ApiException::evaluationNotFound(id);
    }
    return *record;
}

std::vector<EvaluationRecord> EvaluationService::list(const std::optional<std::string>& decisionParam,
                                                      const std::optional<std::string>& customerIdParam,
                                                      int limit) const {
    static const std::regex identifierPattern(kIdentifierRegex);
    std::optional<Decision> decision;
    if (decisionParam.has_value()) {
        decision = parse_decision(*decisionParam);
        if (!decision.has_value()) {
            throw ApiException::invalidQueryParameter("decision must be one of ALLOW, REVIEW, DECLINE.");
        }
    }
    std::optional<std::string> customerId;
    if (customerIdParam.has_value()) {
        if (!std::regex_match(*customerIdParam, identifierPattern)) {
            throw ApiException::invalidQueryParameter("customerId " + std::string(kIdentifierMessage) + ".");
        }
        customerId = *customerIdParam;
    }
    if (limit < kMinListLimit || limit > kMaxListLimit) {
        throw ApiException::invalidQueryParameter("limit must be between " + std::to_string(kMinListLimit)
                                                  + " and " + std::to_string(kMaxListLimit) + ".");
    }
    return store_.findRecent(decision, customerId, limit);
}

HealthStatus build_health(const EvaluationStore& store, const RiskConfig& config, const std::string& version) {
    const std::map<Decision, std::int64_t> counts = store.countByDecision();
    HealthStatus health;
    health.status = "UP";
    health.version = version.empty() ? "unknown" : version;
    health.rulesVersion = config.rulesVersion;
    auto countOf = [&counts](Decision decision) {
        const auto it = counts.find(decision);
        return it == counts.end() ? std::int64_t{0} : it->second;
    };
    health.allow = countOf(Decision::ALLOW);
    health.review = countOf(Decision::REVIEW);
    health.decline = countOf(Decision::DECLINE);
    health.total = health.allow + health.review + health.decline;
    return health;
}

}  // namespace risklens
