#pragma once

#include <stdexcept>
#include <string>

namespace risklens {

/** Expected API failure with a stable HTTP status, error code and message. */
class ApiException : public std::runtime_error {
public:
    ApiException(int status, std::string code, const std::string& message)
        : std::runtime_error(message), status_(status), code_(std::move(code)) {}

    int status() const noexcept {
        return status_;
    }

    const std::string& code() const noexcept {
        return code_;
    }

    static ApiException validationFailed(const std::string& message) {
        return ApiException(422, "VALIDATION_FAILED", message);
    }

    static ApiException invalidRequestBody() {
        return ApiException(422, "INVALID_REQUEST_BODY",
                            "Request body must be a valid JSON evaluation matching the schema without unknown fields.");
    }

    static ApiException invalidIdempotencyKey(const std::string& message) {
        return ApiException(422, "INVALID_IDEMPOTENCY_KEY", message);
    }

    static ApiException idempotencyConflict() {
        return ApiException(409, "IDEMPOTENCY_KEY_REUSED",
                            "Idempotency-Key was already used with a different payload.");
    }

    static ApiException evaluationNotFound(const std::string& id) {
        return ApiException(404, "EVALUATION_NOT_FOUND", "Evaluation '" + id + "' was not found.");
    }

    static ApiException invalidQueryParameter(const std::string& message) {
        return ApiException(400, "INVALID_QUERY_PARAMETER", message);
    }

private:
    int status_;
    std::string code_;
};

}  // namespace risklens
