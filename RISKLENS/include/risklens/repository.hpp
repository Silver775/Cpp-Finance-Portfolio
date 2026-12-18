#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "risklens/domain.hpp"

namespace risklens {

/** Raised when an evaluation id or idempotency key already exists. */
class DuplicateKeyError : public std::runtime_error {
public:
    explicit DuplicateKeyError(const std::string& message) : std::runtime_error(message) {}
};

/**
 * Thread-safe evaluation repository. Without a file it is purely in-memory (demo/tests).
 * With a file it loads the snapshot at startup and rewrites a JSON snapshot after every
 * successful insert using a temporary file and replacement.
 */
class EvaluationStore {
public:
    explicit EvaluationStore(std::optional<std::filesystem::path> persistenceFile = std::nullopt);

    /** Inserts a record, assigning its sequence number. Throws DuplicateKeyError. */
    EvaluationRecord insert(EvaluationRecord record);

    std::optional<EvaluationRecord> findById(const std::string& id) const;
    std::optional<EvaluationRecord> findByIdempotencyKey(const std::string& idempotencyKey) const;
    std::vector<EvaluationRecord> findRecent(std::optional<Decision> decision,
                                             const std::optional<std::string>& customerId,
                                             int limit) const;

    std::int64_t countAllByCustomer(const std::string& customerId) const;
    std::int64_t countByCustomerSince(const std::string& customerId, std::int64_t sinceMillis) const;
    std::int64_t countDeclinesByCustomerSince(const std::string& customerId,
                                              std::int64_t sinceMillis) const;
    std::map<Decision, std::int64_t> countByDecision() const;

    bool persistent() const noexcept;
    const std::optional<std::filesystem::path>& persistenceFile() const noexcept;

private:
    void load();
    void saveLocked() const;

    mutable std::mutex mutex_;
    std::vector<EvaluationRecord> records_;
    std::int64_t nextSeq_ = 1;
    std::optional<std::filesystem::path> file_;
};

}  // namespace risklens
