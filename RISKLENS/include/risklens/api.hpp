#pragma once

#include <optional>
#include <string>
#include <vector>

#include "risklens/config.hpp"
#include "risklens/domain.hpp"
#include "risklens/http.hpp"
#include "risklens/repository.hpp"
#include "risklens/service.hpp"

namespace risklens {

/**
 * Parses and validates a POST /evaluations JSON body. Invalid JSON, wrong types or
 * unknown fields raise 422 INVALID_REQUEST_BODY; schema violations raise 422
 * VALIDATION_FAILED with sorted "field: message" entries joined by "; ".
 */
EvaluationRequest parse_evaluation_request(const std::string& body);

/** ISO-8601 UTC instant for epoch milliseconds, for example 2026-01-15T10:00:00Z. */
std::string format_instant(std::int64_t epochMillis);

/** Serializes one evaluation (with its replayed flag) as the public API representation. */
std::string evaluation_to_json(const EvaluationRecord& record, bool replayed);

std::string list_to_json(const std::vector<EvaluationRecord>& items);
std::string health_to_json(const HealthStatus& health);
std::string error_to_json(const std::string& code, const std::string& message);

/** Routes REST requests to the evaluation service and renders the stable error envelope. */
class ApiRouter {
public:
    ApiRouter(EvaluationService& service, const EvaluationStore& store, const RiskConfig& config,
              std::string version = kVersion);

    /** Handles one request; never throws, unexpected failures become 500 INTERNAL_ERROR. */
    HttpResponse handle(const HttpRequest& request) const;

private:
    HttpResponse dispatch(const HttpRequest& request) const;
    HttpResponse handleCreate(const HttpRequest& request) const;
    HttpResponse handleList(const HttpRequest& request) const;

    EvaluationService& service_;
    const EvaluationStore& store_;
    const RiskConfig& config_;
    std::string version_;
};

}  // namespace risklens
