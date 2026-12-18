#pragma once

#include <optional>
#include <string>

#include "risklens/domain.hpp"

namespace risklens {

inline constexpr const char* kIdempotencyKeyDescription =
        "^[A-Za-z0-9][A-Za-z0-9_.:-]*$ with 1 to 80 characters";

/** Lowercase hexadecimal SHA-256 digest of the input bytes. */
std::string sha256_hex(const std::string& input);

/** Canonical SHA-256 payload hash used for idempotency comparisons. */
std::string payload_hash(const EvaluationRequest& request);

/**
 * Returns nullopt when the header is absent, the key when valid, or throws a
 * 422 INVALID_IDEMPOTENCY_KEY API exception.
 */
std::optional<std::string> validate_idempotency_key(const std::optional<std::string>& rawKey);

}  // namespace risklens
