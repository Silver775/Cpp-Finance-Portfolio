#include "risklens/api.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <regex>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "risklens/errors.hpp"

namespace risklens {

namespace {

using json = nlohmann::json;
using ordered_json = nlohmann::ordered_json;

std::string trim_ows(const std::string& value) {
    std::size_t begin = 0;
    while (begin < value.size() && (value[begin] == ' ' || value[begin] == '\t')) {
        ++begin;
    }
    std::size_t end = value.size();
    while (end > begin && (value[end - 1] == ' ' || value[end - 1] == '\t')) {
        --end;
    }
    return value.substr(begin, end - begin);
}

std::string lower_ascii(std::string value) {
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

std::string url_decode(const std::string& value, bool plusAsSpace) {
    std::string result;
    result.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        const char ch = value[i];
        if (ch == '%' && i + 2 < value.size()) {
            const int high = hex_value(value[i + 1]);
            const int low = hex_value(value[i + 2]);
            if (high >= 0 && low >= 0) {
                result += static_cast<char>((high << 4) | low);
                i += 2;
                continue;
            }
        }
        if (ch == '+' && plusAsSpace) {
            result += ' ';
        } else {
            result += ch;
        }
    }
    return result;
}

std::map<std::string, std::string> parse_query(const std::string& query) {
    std::map<std::string, std::string> params;
    std::size_t start = 0;
    while (start <= query.size() && !query.empty()) {
        const std::size_t ampersand = query.find('&', start);
        const std::string pair = query.substr(start, ampersand == std::string::npos ? std::string::npos
                                                                                   : ampersand - start);
        if (!pair.empty()) {
            const std::size_t equals = pair.find('=');
            const std::string rawKey = equals == std::string::npos ? pair : pair.substr(0, equals);
            const std::string rawValue = equals == std::string::npos ? std::string() : pair.substr(equals + 1);
            params[url_decode(rawKey, true)] = url_decode(rawValue, true);
        }
        if (ampersand == std::string::npos) {
            break;
        }
        start = ampersand + 1;
    }
    return params;
}

bool is_json_content_type(const std::string& value) {
    const std::size_t semicolon = value.find(';');
    const std::string mediaType = lower_ascii(trim_ows(value.substr(0, semicolon)));
    return mediaType == "application/json";
}

HttpResponse json_response(int status, std::string body) {
    HttpResponse response;
    response.status = status;
    response.headers["Content-Type"] = "application/json";
    response.body = std::move(body);
    return response;
}

HttpResponse method_not_allowed(const std::string& allowed) {
    HttpResponse response = json_response(
            405, error_to_json("METHOD_NOT_ALLOWED", "HTTP method is not supported for this resource."));
    response.headers["Allow"] = allowed;
    return response;
}

bool parse_limit(const std::string& raw, int& limit) {
    if (raw.empty()) {
        return false;
    }
    std::string text = raw;
    if (text.front() == '+') {
        text.erase(text.begin());
        if (text.empty()) {
            return false;
        }
    }
    std::int64_t value = 0;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    if (result.ec != std::errc{} || result.ptr != last || value < std::numeric_limits<int>::min()
            || value > std::numeric_limits<int>::max()) {
        return false;
    }
    limit = static_cast<int>(value);
    return true;
}

ordered_json rule_hit_to_json(const RuleHit& hit) {
    ordered_json item;
    item["code"] = hit.code;
    item["points"] = hit.points;
    item["description"] = hit.description;
    return item;
}

}  // namespace

bool HttpRequest::hasHeader(const std::string& lowerName) const {
    return headers.find(lowerName) != headers.end();
}

std::string HttpRequest::header(const std::string& lowerName) const {
    const auto it = headers.find(lowerName);
    return it == headers.end() ? std::string() : it->second;
}

EvaluationRequest parse_evaluation_request(const std::string& body) {
    static const std::regex identifierPattern(kIdentifierRegex);
    static const std::regex currencyPattern(kCurrencyRegex);
    static const std::regex countryPattern(kCountryRegex);

    json root = json::parse(body, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        throw ApiException::invalidRequestBody();
    }
    static const std::vector<std::string> knownFields = {
            "customerId", "merchantId", "amountMinor", "currency", "cardCountry", "ipCountry"};
    for (auto it = root.begin(); it != root.end(); ++it) {
        if (std::find(knownFields.begin(), knownFields.end(), it.key()) == knownFields.end()) {
            throw ApiException::invalidRequestBody();
        }
    }

    EvaluationRequest request;
    std::vector<std::string> errors;
    auto readString = [&root, &errors](const std::string& field, std::string& target) -> bool {
        const auto it = root.find(field);
        if (it == root.end() || it->is_null()) {
            errors.push_back(field + ": must not be null");
            return false;
        }
        if (!it->is_string()) {
            throw ApiException::invalidRequestBody();
        }
        target = it->get<std::string>();
        return true;
    };

    const bool hasCustomer = readString("customerId", request.customerId);
    const bool hasMerchant = readString("merchantId", request.merchantId);
    bool hasAmount = false;
    {
        const auto it = root.find("amountMinor");
        if (it == root.end() || it->is_null()) {
            errors.push_back("amountMinor: must not be null");
        } else if (it->is_number_unsigned()) {
            const std::uint64_t value = it->get<std::uint64_t>();
            if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                throw ApiException::invalidRequestBody();
            }
            request.amountMinor = static_cast<std::int64_t>(value);
            hasAmount = true;
        } else if (it->is_number_integer()) {
            request.amountMinor = it->get<std::int64_t>();
            hasAmount = true;
        } else {
            throw ApiException::invalidRequestBody();
        }
    }
    const bool hasCurrency = readString("currency", request.currency);
    const bool hasCardCountry = readString("cardCountry", request.cardCountry);
    const bool hasIpCountry = readString("ipCountry", request.ipCountry);

    if (hasCustomer && !std::regex_match(request.customerId, identifierPattern)) {
        errors.push_back("customerId: " + std::string(kIdentifierMessage));
    }
    if (hasMerchant && !std::regex_match(request.merchantId, identifierPattern)) {
        errors.push_back("merchantId: " + std::string(kIdentifierMessage));
    }
    if (hasAmount && request.amountMinor < 1) {
        errors.push_back("amountMinor: must be greater than or equal to 1");
    }
    if (hasCurrency && !std::regex_match(request.currency, currencyPattern)) {
        errors.push_back("currency: " + std::string(kCurrencyMessage));
    }
    if (hasCardCountry && !std::regex_match(request.cardCountry, countryPattern)) {
        errors.push_back("cardCountry: " + std::string(kCountryMessage));
    }
    if (hasIpCountry && !std::regex_match(request.ipCountry, countryPattern)) {
        errors.push_back("ipCountry: " + std::string(kCountryMessage));
    }

    if (!errors.empty()) {
        std::sort(errors.begin(), errors.end());
        std::string message;
        for (std::size_t i = 0; i < errors.size(); ++i) {
            if (i > 0) {
                message += "; ";
            }
            message += errors[i];
        }
        throw ApiException::validationFailed(message);
    }
    if (!hasCustomer || !hasMerchant || !hasAmount || !hasCurrency || !hasCardCountry || !hasIpCountry) {
        throw ApiException::validationFailed("Request validation failed.");
    }
    return request;
}

std::string format_instant(std::int64_t epochMillis) {
    const std::int64_t seconds = epochMillis / 1000;
    const std::time_t time = static_cast<std::time_t>(seconds);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &time);
#else
    gmtime_r(&time, &utc);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buffer;
}

std::string evaluation_to_json(const EvaluationRecord& record, bool replayed) {
    ordered_json root;
    root["id"] = record.id;
    root["customerId"] = record.customerId;
    root["merchantId"] = record.merchantId;
    root["amountMinor"] = record.amountMinor;
    root["currency"] = record.currency;
    root["cardCountry"] = record.cardCountry;
    root["ipCountry"] = record.ipCountry;
    root["score"] = record.score;
    root["decision"] = to_string(record.decision);
    root["rulesVersion"] = record.rulesVersion;
    root["createdAt"] = format_instant(record.createdAtMillis);
    root["ruleHits"] = ordered_json::array();
    for (const RuleHit& hit : record.ruleHits) {
        root["ruleHits"].push_back(rule_hit_to_json(hit));
    }
    root["replayed"] = replayed;
    return root.dump();
}

std::string list_to_json(const std::vector<EvaluationRecord>& items) {
    ordered_json root;
    root["items"] = ordered_json::array();
    for (const EvaluationRecord& record : items) {
        root["items"].push_back(ordered_json::parse(evaluation_to_json(record, false)));
    }
    root["count"] = static_cast<int>(items.size());
    return root.dump();
}

std::string health_to_json(const HealthStatus& health) {
    ordered_json root;
    root["status"] = health.status;
    root["version"] = health.version;
    root["rulesVersion"] = health.rulesVersion;
    ordered_json counts;
    counts["ALLOW"] = health.allow;
    counts["REVIEW"] = health.review;
    counts["DECLINE"] = health.decline;
    counts["total"] = health.total;
    root["counts"] = std::move(counts);
    return root.dump();
}

std::string error_to_json(const std::string& code, const std::string& message) {
    ordered_json root;
    ordered_json error;
    error["code"] = code;
    error["message"] = message;
    root["error"] = std::move(error);
    return root.dump();
}

ApiRouter::ApiRouter(EvaluationService& service, const EvaluationStore& store, const RiskConfig& config,
                     std::string version)
    : service_(service), store_(store), config_(config), version_(std::move(version)) {}

HttpResponse ApiRouter::handle(const HttpRequest& request) const {
    try {
        return dispatch(request);
    } catch (const ApiException& ex) {
        return json_response(ex.status(), error_to_json(ex.code(), ex.what()));
    } catch (const std::exception& ex) {
        std::cerr << "Unhandled API error: " << ex.what() << "\n";
        return json_response(500, error_to_json("INTERNAL_ERROR", "Unexpected server error."));
    } catch (...) {
        std::cerr << "Unhandled API error: unknown exception\n";
        return json_response(500, error_to_json("INTERNAL_ERROR", "Unexpected server error."));
    }
}

HttpResponse ApiRouter::dispatch(const HttpRequest& request) const {
    const std::string& path = request.path;
    if (path == "/health") {
        if (request.method != "GET") {
            return method_not_allowed("GET");
        }
        return json_response(200, health_to_json(build_health(store_, config_, version_)));
    }
    if (path == "/evaluations") {
        if (request.method == "GET") {
            return handleList(request);
        }
        if (request.method == "POST") {
            return handleCreate(request);
        }
        return method_not_allowed("GET, POST");
    }
    static const std::string prefix = "/evaluations/";
    if (path.rfind(prefix, 0) == 0 && path.size() > prefix.size()
            && path.find('/', prefix.size()) == std::string::npos) {
        if (request.method != "GET") {
            return method_not_allowed("GET");
        }
        const std::string id = url_decode(path.substr(prefix.size()), false);
        return json_response(200, evaluation_to_json(service_.getById(id), false));
    }
    return json_response(404, error_to_json("NOT_FOUND", "Resource not found."));
}

HttpResponse ApiRouter::handleCreate(const HttpRequest& request) const {
    if (!is_json_content_type(request.header("content-type"))) {
        return json_response(415, error_to_json("UNSUPPORTED_MEDIA_TYPE", "Content-Type must be application/json."));
    }
    std::optional<std::string> rawKey;
    if (request.hasHeader("idempotency-key")) {
        rawKey = request.header("idempotency-key");
    }
    const EvaluationRequest evaluationRequest = parse_evaluation_request(request.body);
    const EvaluationResult result = service_.create(evaluationRequest, rawKey);
    HttpResponse response = json_response(result.replayed ? 200 : 201,
                                          evaluation_to_json(result.record, result.replayed));
    if (!result.replayed) {
        response.headers["Location"] = "/evaluations/" + result.record.id;
    }
    return response;
}

HttpResponse ApiRouter::handleList(const HttpRequest& request) const {
    const std::map<std::string, std::string> query = parse_query(request.query);
    std::optional<std::string> decision;
    std::optional<std::string> customerId;
    const auto decisionIt = query.find("decision");
    if (decisionIt != query.end()) {
        decision = decisionIt->second;
    }
    const auto customerIt = query.find("customerId");
    if (customerIt != query.end()) {
        customerId = customerIt->second;
    }
    int limit = 50;
    const auto limitIt = query.find("limit");
    if (limitIt != query.end() && !parse_limit(limitIt->second, limit)) {
        throw ApiException::invalidQueryParameter("Invalid value for query parameter 'limit'.");
    }
    return json_response(200, list_to_json(service_.list(decision, customerId, limit)));
}

}  // namespace risklens
