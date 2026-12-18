#include "risklens/repository.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

#include "risklens/domain.hpp"

namespace risklens {

namespace {

using json = nlohmann::json;

json record_to_json(const EvaluationRecord& record) {
    json hits = json::array();
    for (const RuleHit& hit : record.ruleHits) {
        hits.push_back(json{{"code", hit.code}, {"points", hit.points}, {"description", hit.description}});
    }
    json item;
    item["seq"] = record.seq;
    item["id"] = record.id;
    item["customerId"] = record.customerId;
    item["merchantId"] = record.merchantId;
    item["amountMinor"] = record.amountMinor;
    item["currency"] = record.currency;
    item["cardCountry"] = record.cardCountry;
    item["ipCountry"] = record.ipCountry;
    if (record.idempotencyKey.has_value()) {
        item["idempotencyKey"] = *record.idempotencyKey;
    } else {
        item["idempotencyKey"] = nullptr;
    }
    item["payloadHash"] = record.payloadHash;
    item["score"] = record.score;
    item["decision"] = to_string(record.decision);
    item["rulesVersion"] = record.rulesVersion;
    item["createdAtMillis"] = record.createdAtMillis;
    item["ruleHits"] = std::move(hits);
    return item;
}

EvaluationRecord record_from_json(const json& item) {
    EvaluationRecord record;
    record.seq = item.at("seq").get<std::int64_t>();
    record.id = item.at("id").get<std::string>();
    record.customerId = item.at("customerId").get<std::string>();
    record.merchantId = item.at("merchantId").get<std::string>();
    record.amountMinor = item.at("amountMinor").get<std::int64_t>();
    record.currency = item.at("currency").get<std::string>();
    record.cardCountry = item.at("cardCountry").get<std::string>();
    record.ipCountry = item.at("ipCountry").get<std::string>();
    const json& key = item.at("idempotencyKey");
    if (!key.is_null()) {
        record.idempotencyKey = key.get<std::string>();
    }
    record.payloadHash = item.at("payloadHash").get<std::string>();
    record.score = item.at("score").get<int>();
    const std::string decision = item.at("decision").get<std::string>();
    const std::optional<Decision> parsedDecision = parse_decision(decision);
    if (!parsedDecision.has_value()) {
        throw std::runtime_error("unknown decision '" + decision + "'");
    }
    record.decision = *parsedDecision;
    record.rulesVersion = item.at("rulesVersion").get<std::string>();
    record.createdAtMillis = item.at("createdAtMillis").get<std::int64_t>();
    for (const json& hit : item.at("ruleHits")) {
        record.ruleHits.push_back(RuleHit{hit.at("code").get<std::string>(), hit.at("points").get<int>(),
                                          hit.at("description").get<std::string>()});
    }
    return record;
}

}  // namespace

EvaluationStore::EvaluationStore(std::optional<std::filesystem::path> persistenceFile)
    : file_(std::move(persistenceFile)) {
    if (file_.has_value()) {
        load();
    }
}

bool EvaluationStore::persistent() const noexcept {
    return file_.has_value();
}

const std::optional<std::filesystem::path>& EvaluationStore::persistenceFile() const noexcept {
    return file_;
}

void EvaluationStore::load() {
    std::error_code ec;
    if (!std::filesystem::exists(*file_, ec)) {
        return;
    }
    std::ifstream input(*file_, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot read store: " + file_->string());
    }
    try {
        json root;
        input >> root;
        std::int64_t storedNextSeq = root.at("nextSeq").get<std::int64_t>();
        std::int64_t maxSeq = 0;
        for (const json& item : root.at("evaluations")) {
            EvaluationRecord record = record_from_json(item);
            maxSeq = std::max(maxSeq, record.seq);
            records_.push_back(std::move(record));
        }
        nextSeq_ = std::max(storedNextSeq, maxSeq + 1);
    } catch (const std::exception& ex) {
        throw std::runtime_error("cannot load store: " + file_->string() + " (" + ex.what() + ")");
    }
}

void EvaluationStore::saveLocked() const {
    if (!file_.has_value()) {
        return;
    }
    const std::filesystem::path& target = *file_;
    std::error_code ec;
    const std::filesystem::path parent = target.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            throw std::runtime_error("cannot write store: " + target.string() + " (" + ec.message() + ")");
        }
    }
    json root;
    root["formatVersion"] = 1;
    root["nextSeq"] = nextSeq_;
    root["evaluations"] = json::array();
    for (const EvaluationRecord& record : records_) {
        root["evaluations"].push_back(record_to_json(record));
    }
    const std::filesystem::path temp = target.string() + ".tmp";
    {
        std::ofstream output(temp, std::ios::binary | std::ios::trunc);
        if (!output) {
            throw std::runtime_error("cannot write store: " + target.string() + " (open failed)");
        }
        const std::string content = root.dump(2) + "\n";
        output.write(content.data(), static_cast<std::streamsize>(content.size()));
        output.flush();
        if (!output) {
            throw std::runtime_error("cannot write store: " + target.string() + " (write failed)");
        }
    }
    std::filesystem::rename(temp, target, ec);
    if (ec) {
        // Windows rename does not replace an existing file; replace the snapshot explicitly.
        std::error_code removeEc;
        std::filesystem::remove(target, removeEc);
        ec.clear();
        std::filesystem::rename(temp, target, ec);
        if (ec) {
            std::error_code cleanupEc;
            std::filesystem::remove(temp, cleanupEc);
            throw std::runtime_error("cannot write store: " + target.string() + " (" + ec.message() + ")");
        }
    }
}

EvaluationRecord EvaluationStore::insert(EvaluationRecord record) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const EvaluationRecord& existing : records_) {
        if (existing.id == record.id) {
            throw DuplicateKeyError("duplicate evaluation id");
        }
        if (record.idempotencyKey.has_value() && existing.idempotencyKey.has_value()
                && *existing.idempotencyKey == *record.idempotencyKey) {
            throw DuplicateKeyError("duplicate idempotency key");
        }
    }
    record.seq = nextSeq_++;
    records_.push_back(record);
    try {
        saveLocked();
    } catch (...) {
        records_.pop_back();
        --nextSeq_;
        throw;
    }
    return record;
}

std::optional<EvaluationRecord> EvaluationStore::findById(const std::string& id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const EvaluationRecord& record : records_) {
        if (record.id == id) {
            return record;
        }
    }
    return std::nullopt;
}

std::optional<EvaluationRecord> EvaluationStore::findByIdempotencyKey(const std::string& idempotencyKey) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const EvaluationRecord& record : records_) {
        if (record.idempotencyKey.has_value() && *record.idempotencyKey == idempotencyKey) {
            return record;
        }
    }
    return std::nullopt;
}

std::vector<EvaluationRecord> EvaluationStore::findRecent(std::optional<Decision> decision,
                                                          const std::optional<std::string>& customerId,
                                                          int limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<EvaluationRecord> matches;
    if (limit <= 0) {
        return matches;
    }
    for (const EvaluationRecord& record : records_) {
        if (decision.has_value() && record.decision != *decision) {
            continue;
        }
        if (customerId.has_value() && record.customerId != *customerId) {
            continue;
        }
        matches.push_back(record);
    }
    std::sort(matches.begin(), matches.end(), [](const EvaluationRecord& left, const EvaluationRecord& right) {
        if (left.createdAtMillis != right.createdAtMillis) {
            return left.createdAtMillis > right.createdAtMillis;
        }
        return left.seq > right.seq;
    });
    if (matches.size() > static_cast<std::size_t>(limit)) {
        matches.resize(static_cast<std::size_t>(limit));
    }
    return matches;
}

std::int64_t EvaluationStore::countAllByCustomer(const std::string& customerId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::int64_t count = 0;
    for (const EvaluationRecord& record : records_) {
        if (record.customerId == customerId) {
            ++count;
        }
    }
    return count;
}

std::int64_t EvaluationStore::countByCustomerSince(const std::string& customerId,
                                                   std::int64_t sinceMillis) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::int64_t count = 0;
    for (const EvaluationRecord& record : records_) {
        if (record.customerId == customerId && record.createdAtMillis >= sinceMillis) {
            ++count;
        }
    }
    return count;
}

std::int64_t EvaluationStore::countDeclinesByCustomerSince(const std::string& customerId,
                                                           std::int64_t sinceMillis) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::int64_t count = 0;
    for (const EvaluationRecord& record : records_) {
        if (record.customerId == customerId && record.decision == Decision::DECLINE
                && record.createdAtMillis >= sinceMillis) {
            ++count;
        }
    }
    return count;
}

std::map<Decision, std::int64_t> EvaluationStore::countByDecision() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::map<Decision, std::int64_t> counts{{Decision::ALLOW, 0}, {Decision::REVIEW, 0}, {Decision::DECLINE, 0}};
    for (const EvaluationRecord& record : records_) {
        counts[record.decision] += 1;
    }
    return counts;
}

}  // namespace risklens
